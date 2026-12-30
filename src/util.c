/*
 * util.c — мелкие утилиты, не зависящие от модели данных:
 * попадание точки в прямоугольник, отрисовка «кнопки», форматирование
 * размеров, проверка существования файла.
 */
#include "app.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int in_rect(int x, int y, const irect *r)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

/* Простая «кнопка»: заливка, рамка, подпись по центру. */
void button_draw(const irect *r, const char *label, ifont *f, int bg, int fg)
{
    FillAreaRect(r, bg);
    DrawRect(r->x, r->y, r->w, r->h, C_LINE);
    SetFont(f, fg);
    DrawTextRect(r->x, r->y, r->w, r->h, label,
                 ALIGN_CENTER | VALIGN_MIDDLE);
}

/* Человекочитаемый размер: 12 КБ, 3.4 МБ ... */
void fmt_size(long b, char *out, size_t n)
{
    if (b < 0)                 snprintf(out, n, "—");
    else if (b < 1024)         snprintf(out, n, "%ld Б", b);
    else if (b < 1024L * 1024) snprintf(out, n, "%ld КБ", (b + 512) / 1024);
    else                       snprintf(out, n, "%.1f МБ", (double)b / (1024.0 * 1024.0));
}

int file_exists(const char *p)
{
    return access(p, F_OK) == 0;
}

/* Размер файла в байтах или -1, если файла нет. */
long file_size(const char *p)
{
    struct stat st;
    if (stat(p, &st) != 0) return -1;
    return (long)st.st_size;
}

/* Создать каталог со всеми недостающими промежуточными звеньями
 * (аналог `mkdir -p`). Возвращает 0, если в итоге каталог существует. */
int mkdir_p(const char *path)
{
    char tmp[640];
    char *p;

    snprintf(tmp, sizeof tmp, "%s", path);
    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0777);           /* ошибки не страшны: мог уже быть */
            *p = '/';
        }
    }
    mkdir(tmp, 0777);
    return file_exists(tmp) ? 0 : -1;
}
