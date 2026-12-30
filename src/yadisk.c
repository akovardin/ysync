/*
 * yadisk.c — работа с Яндекс.Диском и фоновые задачи.
 *
 * Здесь живёт всё «сетевое»:
 *   - разбор ответов (через json.c) и запросы к REST API (libcurl);
 *   - скачивание файлов по временной ссылке;
 *   - фоновые потоки: получение списка и загрузка книг;
 *   - опрос прогресса главным потоком по таймеру (job_tick).
 *
 * Сеть вынесена в отдельный поток, поэтому интерфейс не «замирает»:
 * главный поток рисует прогресс, пока поток-воркер качает файл.
 */
#include "app.h"

#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>

void net_init(void)
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
    ylog("---- ysync старт ---- curl %s", curl_version());
    ylog("net: проверка сертификата %s, папка \"%s\"",
         cfg_insecure ? "выключена" : "включена", cfg_folder);
}

void net_cleanup(void) { curl_global_cleanup(); }

/* ---------------------------------------------------------------- */
/*  Вспомогательное для libcurl                                     */
/* ---------------------------------------------------------------- */

typedef struct { char *p; size_t n; } mbuf_t;

static size_t mbuf_write(char *ptr, size_t size, size_t nmemb, void *ud)
{
    mbuf_t *m = ud;
    size_t add = size * nmemb;
    char *np = realloc(m->p, m->n + add + 1);
    if (!np) return 0;
    m->p = np;
    memcpy(m->p + m->n, ptr, add);
    m->n += add;
    m->p[m->n] = 0;
    return add;
}

static void curl_common(CURL *c)
{
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "ysync/1.0 (PocketBook)");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    /* Старый libcurl на читалке иногда спотыкается на HTTP/2 у CDN —
       принудительно ходим по HTTP/1.1. */
    curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    if (cfg_insecure) {
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    }
}

/* GET к API с авторизацией; тело копируется в out.
   Возвращает HTTP-код (>=0) или -1 при сетевой ошибке. */
static long api_get(const char *url, mbuf_t *out, char *err, size_t errsz)
{
    CURL *c = curl_easy_init();
    struct curl_slist *h = NULL;
    char auth[600];
    long code = 0;
    CURLcode rc;

    if (!c) { snprintf(err, errsz, "curl init failed"); return -1; }

    snprintf(auth, sizeof auth, "Authorization: OAuth %s", cfg_token);
    h = curl_slist_append(h, auth);
    h = curl_slist_append(h, "Accept: application/json");

    curl_common(c);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mbuf_write);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, out);

    rc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);

    if (rc != CURLE_OK) {
        snprintf(err, errsz, "Сеть: %s", curl_easy_strerror(rc));
        code = -1;
    } else if (code >= 400) {
        char msg[200] = "";
        jget(out->p, "message", msg, sizeof msg);
        snprintf(err, errsz, "HTTP %ld: %s", code, msg[0] ? msg : "ошибка");
    }

    curl_slist_free_all(h);
    curl_easy_cleanup(c);
    return code;
}

/* Получить временную ссылку на скачивание файла (resources/download). */
static int resolve_download_url(const char *item_path, char *href, size_t hrefsz,
                                char *err, size_t errsz)
{
    char *esc = curl_easy_escape(NULL, item_path, (int)strlen(item_path));
    char url[1024];
    mbuf_t body = { NULL, 0 };
    long code;
    int ok = 0;

    snprintf(url, sizeof url, API_RES "/download?path=%s", esc ? esc : "");
    if (esc) curl_free(esc);

    code = api_get(url, &body, err, errsz);
    if (code == 200 && body.p) {
        if (jget(body.p, "href", href, hrefsz)) ok = 1;
        else snprintf(err, errsz, "В ответе нет ссылки на скачивание");
    } else if (code >= 0 && code != 200) {
        snprintf(err, errsz, "Не удалось получить ссылку (HTTP %ld)", code);
    }
    free(body.p);
    return ok;
}

/* Прогресс скачивания: обновляет g_dl_*, прерывает передачу по g_cancel. */
static int dl_progress(void *ud, curl_off_t dltotal, curl_off_t dlnow,
                       curl_off_t ultotal, curl_off_t ulnow)
{
    (void)ud; (void)ultotal; (void)ulnow;
    if (g_cancel) return 1;               /* ненулевое — отменяем */
    g_dl_got = (long)dlnow;
    if (dltotal > 0) g_dl_size = (long)dltotal;
    return 0;
}

/* Скачать одну книгу в cfg_localdir. 0 — успех.
 *
 * Пишем во временный файл «<имя>.part» и переименовываем в конечное имя
 * только если скачался весь файл целиком (проверяем размер). Так в папке
 * никогда не оказывается недокачанная «книга», которую приложение потом
 * считало бы готовой. */
static int download_one(const book_t *b, char *err, size_t errsz)
{
    char href[2048];
    char out[320];
    char tmp[340];
    CURL *c;
    FILE *f;
    CURLcode rc;
    long code = 0;
    long fsize;

    ylog("download: \"%s\" (%ld Б)", b->name, b->size);

    if (!resolve_download_url(b->path, href, sizeof href, err, errsz)) {
        ylog("download: ссылку получить не удалось: %s", err);
        return -1;
    }
    ylog("download: ссылка получена (%d символов)", (int)strlen(href));

    snprintf(out, sizeof out, "%s/%s", cfg_localdir, b->name);
    snprintf(tmp, sizeof tmp, "%s.part", out);
    mkdir_p(cfg_localdir);            /* на случай смены папки в меню */
    f = fopen(tmp, "wb");
    if (!f) {
        snprintf(err, errsz, "Не могу открыть %s", tmp);
        ylog("download: fopen не удался: %s", tmp);
        return -1;
    }

    c = curl_easy_init();
    if (!c) { fclose(f); snprintf(err, errsz, "curl init failed"); return -1; }

    {
        /* Ссылка из resources/download уже подписана, токен ей не нужен —
           на чужой хост (downloader.disk.yandex.ru) OAuth-заголовок не шлём. */
        curl_common(c);
        curl_easy_setopt(c, CURLOPT_URL, href);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, dl_progress);
        curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 128 * 1024L);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        /* Книги бывают большими: общий таймаут не ставим, но прерываем
           передачу, если скорость упала почти до нуля (зависшее соединение). */
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 0L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 256L);   /* байт/с */
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);     /* сек */
        /* HTTP-ошибки (403/404/…) тоже считаем ошибкой, чтобы не сохранить
           вместо книги страницу с ошибкой. */
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);

        rc = curl_easy_perform(c);
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    }
    curl_easy_cleanup(c);
    if (rc == CURLE_OK) {
        /* Сбрасываем данные на диск до конца, чтобы файл был целым,
           даже если читалку сразу выключат или подключат к USB. */
        fflush(f);
        fsync(fileno(f));
    }
    if (fclose(f) != 0 && rc == CURLE_OK)
        rc = CURLE_WRITE_ERROR;           /* не смогли сбросить данные на диск */

    if (rc != CURLE_OK) {
        if (g_cancel) snprintf(err, errsz, "Отменено");
        else if (code >= 400) snprintf(err, errsz, "HTTP %ld", code);
        else snprintf(err, errsz, "Сеть: %s", curl_easy_strerror(rc));
        ylog("download: ошибка rc=%d (%s), HTTP %ld, скачано %ld Б",
             (int)rc, curl_easy_strerror(rc), code, (long)g_dl_got);
        unlink(tmp);                       /* не оставляем битый файл */
        return -1;
    }

    /* Убеждаемся, что скачался весь файл: у Яндекса размер в списке точный. */
    fsize = file_size(tmp);
    if (b->size > 0 && fsize != b->size) {
        snprintf(err, errsz, "Скачано %ld из %ld Б", fsize, b->size);
        ylog("download: размер не совпал (%ld != %ld) — удаляю %s",
             fsize, b->size, tmp);
        unlink(tmp);
        return -1;
    }

    if (rename(tmp, out) != 0) {
        snprintf(err, errsz, "Не могу переименовать в %s", out);
        ylog("download: rename не удался: %s -> %s", tmp, out);
        unlink(tmp);
        return -1;
    }

    ylog("download: готово, записано %ld Б -> %s", fsize, out);
    return 0;
}

/* ---------------------------------------------------------------- */
/*  Библиотека читалки                                              */
/* ---------------------------------------------------------------- */

/* Сказать библиотеке читалки, что появились новые книги.
 *
 * Скачанные файлы сами по себе лежат на диске, но «Библиотека» их не
 * видит, пока не просканирует папку. Запускаем системный сканер
 * отдельным процессом (как делает, например, клиент Nextcloud),
 * ждём его завершения (по строке «Scan total») и, если он «завис»,
 * снимаем. */
static void library_rescan(void)
{
    const char *scanlog = CONFIG_DIR "/ysync.scan";
    pid_t pid = fork();
    int i, done = 0;

    if (pid == 0) {
        /* Дочерний процесс: запускаем сканер, вывод — в файл. */
        int fd = open(scanlog, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }
        setsid();
        execl("/ebrmain/bin/scanner.app", "scanner.app", (char *)NULL);
        _exit(127);                       /* сканер не найден/не запустился */
    }
    if (pid < 0) return;                  /* fork не удался — не критично */

    /* Родитель: ждём до ~15 секунд. */
    for (i = 0; i < 15 && !done; i++) {
        int st;
        FILE *f;
        sleep(1);
        if (waitpid(pid, &st, WNOHANG) == pid) { done = 1; break; }
        f = fopen(scanlog, "rb");
        if (f) {
            char buf[512];
            size_t n = fread(buf, 1, sizeof buf - 1, f);
            buf[n] = 0;
            fclose(f);
            if (strstr(buf, "Scan total")) done = 1;
        }
    }
    if (!done) kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    remove(scanlog);
    ylog("library: сканирование завершено (%s)", done ? "ок" : "таймаут");
}

/* ---------------------------------------------------------------- */
/*  Фоновые потоки                                                  */
/* ---------------------------------------------------------------- */

/* Собрать список файлов из cfg_folder (с постраничной догрузкой). */
static void *list_worker(void *arg)
{
    (void)arg;
    mbuf_t body = { NULL, 0 };
    char err[256] = "";
    char *esc = curl_easy_escape(NULL, cfg_folder, (int)strlen(cfg_folder));
    int offset = 0, n = 0, ok = 1;
    char url[1400];

    while (ok && n < MAX_BOOKS) {
        const char *items;
        snprintf(url, sizeof url,
                 API_RES "?path=%s&limit=%d&offset=%d&sort=name"
                 "&fields=name,_embedded.items.name,_embedded.items.type,"
                 "_embedded.items.size,_embedded.items.path",
                 esc ? esc : "", PAGE_LIMIT, offset);

        free(body.p);
        body.p = NULL; body.n = 0;

        if (api_get(url, &body, err, sizeof err) != 200 || !body.p) {
            ok = 0;
            break;
        }
        items = jitems(body.p);
        if (!items) break;                /* пустая папка */

        {
            const char *p = items + 1;
            int got = 0;
            while ((p = jskip(p)) && *p && *p != ']') {
                if (*p == ',') { p++; continue; }
                if (*p != '{') break;
                {
                    const char *end = jmatch(p);
                    char name[256] = "", type[16] = "", path[512] = "";
                    if (!end) break;
                    jget(p, "name", name, sizeof name);
                    jget(p, "type", type, sizeof type);
                    jget(p, "path", path, sizeof path);
                    if (name[0] && n < MAX_BOOKS) {
                        snprintf(g_books[n].name, sizeof g_books[n].name, "%s", name);
                        snprintf(g_books[n].path, sizeof g_books[n].path, "%s", path);
                        g_books[n].is_dir = (strcmp(type, "dir") == 0);
                        g_books[n].size = jget_long(p, "size", -1);
                        g_books[n].downloaded = 0;
                        n++;
                    }
                    got++;
                    p = end + 1;
                }
            }
            if (got < PAGE_LIMIT) break;  /* это была последняя страница */
            offset += got;
        }
    }
    if (esc) curl_free(esc);
    free(body.p);

    if (ok) {
        g_nbooks = n;
        g_top = 0;                    /* новый список — показываем первую страницу */
        refresh_downloaded();
        g_job_res = RES_OK;
        ylog("list: получено %d файлов из папки \"%s\"", n, cfg_folder);
    } else {
        snprintf(g_dl_err, sizeof g_dl_err, "%s", err[0] ? err : "Ошибка сети");
        g_job_res = RES_ERR;
        ylog("list: ошибка: %s", g_dl_err);
    }
    __sync_synchronize();
    g_busy = 0;
    return NULL;
}

/* Скачать одну книгу (idx >= 0) или все недостающие (idx < 0). */
static void *dl_worker(void *arg)
{
    int idx = (int)(long)arg;
    char err[256] = "";
    int i, stop = 0;

    if (idx >= 0) {
        g_dl_total_n = 1;
        g_dl_done = 0;
    } else {
        int cnt = 0;
        for (i = 0; i < g_nbooks; i++)
            if (!g_books[i].is_dir && !g_books[i].downloaded) cnt++;
        g_dl_total_n = cnt;
        g_dl_done = 0;
        if (cnt == 0) { g_job_res = RES_OK; goto out; }
    }

    for (i = (idx >= 0 ? idx : 0); i < g_nbooks && !stop; i++) {
        if (idx < 0 && (g_books[i].is_dir || g_books[i].downloaded))
            continue;

        g_dl_index = i;
        g_dl_got = 0;
        g_dl_size = g_books[i].size > 0 ? g_books[i].size : 0;
        snprintf(g_dl_name, sizeof g_dl_name, "%s", g_books[i].name);

        if (download_one(&g_books[i], err, sizeof err) == 0) {
            g_books[i].downloaded = 1;
            g_dl_done++;
        } else if (g_cancel) {
            g_job_res = RES_CANCEL;
            stop = 1;
            break;
        } else {
            /* пропускаем ошибку и идём дальше, запомнив последнюю */
            snprintf(g_dl_err, sizeof g_dl_err, "%s", err);
        }
        if (idx >= 0) break;              /* одиночная загрузка — одна итерация */
        if (g_cancel) { g_job_res = RES_CANCEL; stop = 1; }
    }

    if (g_cancel) g_job_res = RES_CANCEL;
    else if (g_job_res != RES_ERR) g_job_res = RES_OK;

out:
    __sync_synchronize();
    g_busy = 0;
    /* Скачали хоть что-то — просим библиотеку проиндексировать папку,
       чтобы книги сразу появились в «Библиотеке» читалки. */
    if (g_dl_done > 0)
        library_rescan();
    return NULL;
}

/* Запустить фоновую задачу и таймер опроса. idx = -1 -> «всё». */
void start_job(job_kind_t kind, int idx)
{
    pthread_t th;
    pthread_attr_t at;

    if (g_busy) return;
    g_cancel = 0;
    g_job_res = RES_NONE;
    g_job_kind = kind;
    g_dl_err[0] = 0;
    ylog("job: старт %s (idx=%d), папка=\"%s\"",
         kind == JOB_LIST ? "список" : "скачивание", idx, cfg_folder);
    if (kind == JOB_DL) {
        g_dl_index = idx;
        g_dl_got = 0;
        g_dl_done = 0;
        if (idx >= 0 && idx < g_nbooks) {
            snprintf(g_dl_name, sizeof g_dl_name, "%s", g_books[idx].name);
            g_dl_size = g_books[idx].size > 0 ? g_books[idx].size : 0;
        } else {
            g_dl_name[0] = 0;
            g_dl_size = 0;
        }
    }

    g_busy = 1;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &at, kind == JOB_LIST ? list_worker : dl_worker,
                       (void *)(long)idx) != 0) {
        g_busy = 0;
        g_job_res = RES_ERR;
        snprintf(g_dl_err, sizeof g_dl_err, "Не удалось запустить поток");
    }
    pthread_attr_destroy(&at);

    /* Пока поток работает, главный поток раз в JOB_TICK_MS рисует прогресс. */
    ClearTimerByName(TIMER_JOB);
    SetWeakTimer(TIMER_JOB, job_tick, JOB_TICK_MS);

    ui_draw();
    if (g_busy) ui_draw_panel();           /* сразу показываем панель прогресса */
}

/* Опрос фоновой задачи (вызывается таймером в главном потоке). */
void job_tick(void)
{
    if (g_busy) {
        if (g_job_kind == JOB_DL) ui_draw_panel();
        else                      PartialUpdate(panel_x, panel_y, panel_w, panel_h);
        SetWeakTimer(TIMER_JOB, job_tick, JOB_TICK_MS);
        return;
    }

    /* Задача завершилась — показываем итог. */
    ClearTimerByName(TIMER_JOB);

    if (g_job_kind == JOB_LIST) {
        if (g_job_res == RES_OK) {
            refresh_downloaded();
            snprintf(g_status, sizeof g_status, "Файлов: %d", g_nbooks);
            if (g_nbooks == 0)
                snprintf(g_status, sizeof g_status, "Папка «%s» пуста", cfg_folder);
        } else {
            snprintf(g_status, sizeof g_status, "Ошибка: %s", g_dl_err);
            Message(ICON_ERROR, "Не удалось получить список", g_dl_err, 6000);
        }
    } else if (g_job_kind == JOB_DL) {
        int single = (g_dl_index >= 0 && g_dl_index < g_nbooks);
        refresh_downloaded();
        if (g_job_res == RES_CANCEL) {
            snprintf(g_status, sizeof g_status, "Загрузка отменена");
        } else if (g_job_res == RES_OK) {
            snprintf(g_status, sizeof g_status, "Скачано: %d\n%s",
                     g_dl_done, cfg_localdir);
        } else {
            snprintf(g_status, sizeof g_status, "Ошибка: %s", g_dl_err);
            Message(ICON_ERROR, "Не удалось скачать книгу", g_dl_err, 6000);
        }
        /* Скачали одну книгу — сразу предложим её открыть. */
        if (single && g_job_res == RES_OK && g_books[g_dl_index].downloaded) {
            char q[400];
            snprintf(q, sizeof q, "«%s»\n\nОткрыть книгу сейчас?",
                     g_books[g_dl_index].name);
            if (DialogSynchro(ICON_QUESTION, "Книга скачана", q,
                              "Открыть", "Позже", NULL) == 1)
                book_open(g_dl_index);
        }
    }

    g_job_kind = JOB_NONE;
    ui_draw();
}
