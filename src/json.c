/*
 * json.c — крошечный разбор ответов Яндекс.Диска.
 *
 * Полноценный JSON-парсер тут не нужен: структура ответов предсказуема,
 * а нам достаточно найти поле внутри объекта и раскодировать строку
 * (в том числе \uXXXX — в именах файлов часто встречается кириллица).
 */
#include "app.h"

#include <stdlib.h>
#include <string.h>

const char *jskip(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static int hex4(const char *p)
{
    int v = 0, i;
    for (i = 0; i < 4 && p[i]; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
    }
    return v;
}

/* Скопировать JSON-строку (p — на открывающей кавычке) в out,
   раскодировав escape-последовательности. Возвращает указатель после
   закрывающей кавычки. */
const char *jstr(const char *p, char *out, size_t outsz)
{
    size_t o = 0;
    if (*p == '"') p++;
    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': if (o + 1 < outsz) out[o++] = '\n'; p++; break;
            case 't': if (o + 1 < outsz) out[o++] = '\t'; p++; break;
            case 'r': if (o + 1 < outsz) out[o++] = '\r'; p++; break;
            case 'b': if (o + 1 < outsz) out[o++] = '\b'; p++; break;
            case 'f': if (o + 1 < outsz) out[o++] = '\f'; p++; break;
            case '/': if (o + 1 < outsz) out[o++] = '/';  p++; break;
            case '\\': if (o + 1 < outsz) out[o++] = '\\'; p++; break;
            case '"': if (o + 1 < outsz) out[o++] = '"';  p++; break;
            case 'u': {
                unsigned cp;
                p++;
                cp = (unsigned)hex4(p);
                p += 4;
                /* суррогатная пара */
                if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                    unsigned lo = (unsigned)hex4(p + 2);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                if (o + 4 < outsz) {
                    if (cp < 0x80) {
                        out[o++] = (char)cp;
                    } else if (cp < 0x800) {
                        out[o++] = (char)(0xC0 | (cp >> 6));
                        out[o++] = (char)(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out[o++] = (char)(0xE0 | (cp >> 12));
                        out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        out[o++] = (char)(0x80 | (cp & 0x3F));
                    } else {
                        out[o++] = (char)(0xF0 | (cp >> 18));
                        out[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                        out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        out[o++] = (char)(0x80 | (cp & 0x3F));
                    }
                }
                break;
            }
            default: if (o + 1 < outsz) out[o++] = *p; p++; break;
            }
        } else {
            if (o + 1 < outsz) out[o++] = *p;
            p++;
        }
    }
    if (outsz) out[o < outsz ? o : outsz - 1] = 0;
    if (*p == '"') p++;
    return p;
}

/* Найти значение поля key на верхнем уровне объекта p (p — на '{').
   Возвращает указатель на значение или NULL. */
const char *jfield(const char *p, const char *key)
{
    int depth = 0;
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        if (*p == '"') {
            char k[128];
            const char *q = jstr(p, k, sizeof k);
            q = jskip(q);
            if (depth == 0 && *q == ':' && strcmp(k, key) == 0)
                return jskip(q + 1);
            p = q;
            continue;
        }
        if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') {
            if (depth == 0) return NULL;
            depth--;
        }
        p++;
    }
    return NULL;
}

/* p — на '{' или '['; вернуть указатель на парную закрывающую скобку. */
const char *jmatch(const char *p)
{
    char open = *p, close = (open == '{') ? '}' : ']';
    char dummy[1];
    int depth = 0;
    while (*p) {
        if (*p == '"') { p = jstr(p, dummy, 0); continue; }
        if (*p == open) depth++;
        else if (*p == close) { depth--; if (depth == 0) return p; }
        p++;
    }
    return NULL;
}

/* Строковое поле объекта в буфер. 1 — успех. */
int jget(const char *obj, const char *key, char *out, size_t outsz)
{
    const char *v = jfield(obj, key);
    if (!v || *v != '"') return 0;
    jstr(v, out, outsz);
    return 1;
}

long jget_long(const char *obj, const char *key, long deflt)
{
    const char *v = jfield(obj, key);
    if (!v) return deflt;
    return strtol(v, NULL, 10);
}

/* Указатель на массив items внутри ответа (или NULL). */
const char *jitems(const char *json)
{
    const char *emb = jfield(json, "_embedded");
    const char *items;
    if (!emb) return NULL;
    items = jfield(emb, "items");
    if (!items || *items != '[') return NULL;
    return items;
}
