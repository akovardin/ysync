/*
 * state.c — определения общего состояния приложения.
 *
 * Все глобальные переменные, объявленные в app.h как extern, живут здесь
 * в одном месте. Так проще видеть, что и где меняется.
 */
#include "app.h"

#include <stdio.h>

/* Шрифты. */
ifont *f_title, *f_text, *f_small, *f_bold;

/* Настройки. */
char cfg_token[512];
char cfg_folder[256];
char cfg_localdir[256];
int  cfg_insecure;

/* Список книг. */
book_t g_books[MAX_BOOKS];
int    g_nbooks;
int    g_top;

/* Фоновая задача. */
volatile int        g_busy;
volatile job_kind_t g_job_kind;
volatile job_res_t  g_job_res;
volatile int        g_cancel;
char g_status[256];
int  g_autostarted;

/* Прогресс скачивания. */
volatile int  g_dl_index;
volatile int  g_dl_done;
volatile int  g_dl_total_n;
volatile long g_dl_got;
volatile long g_dl_size;
char g_dl_name[256];
char g_dl_err[256];

/* Геометрия. */
int  sw, sh;
int  ui_top;   /* начало области приложения (0: кадр уже сдвинут прошивкой) */
int  ui_h;     /* высота области приложения (без системной панели) */
irect r_menu, r_refresh, r_all, r_up, r_down, r_cancel;
int   panel_x, panel_y, panel_w, panel_h;

/* Пересчитать флаги «скачано» по наличию файлов в cfg_localdir.
 *
 * Файл считается скачанным, только если он есть И его размер совпадает с
 * размером файла на Диске: недокачанный «огрызок» — это ещё не книга,
 * его нужно докачать. */
void refresh_downloaded(void)
{
    char p[640];
    int i;
    for (i = 0; i < g_nbooks; i++) {
        long sz;
        if (g_books[i].is_dir) { g_books[i].downloaded = 0; continue; }
        snprintf(p, sizeof p, "%s/%s", cfg_localdir, g_books[i].name);
        sz = file_size(p);
        g_books[i].downloaded =
            (sz >= 0 && (g_books[i].size <= 0 || sz == g_books[i].size));
    }
}
