/*
 * main.c — обработчик событий InkView и точка входа приложения ysync.
 *
 * Всё приложение "живёт" в функции handler(): сюда InkView присылает
 * события (инициализация, показ, касание, клавиши, выход). Реализация
 * отдельных частей вынесена в модули (см. app.h):
 *
 *   state.c   — общее состояние (глобальные переменные);
 *   util.c    — мелкие утилиты (прямоугольники, «кнопка», размеры);
 *   json.c    — разбор ответов Яндекс.Диска;
 *   config.c  — загрузка/сохранение настроек;
 *   yadisk.c  — сеть (libcurl) и фоновые задачи;
 *   book.c    — открытие скачанной книги во встроенной читалке;
 *   ui.c      — отрисовка экрана;
 *   menu.c    — встроенное меню и ввод строк;
 *   main.c    — этот файл: события и main() -> InkViewMain().
 */
#include "app.h"

#include <stdio.h>
#include <sys/stat.h>

/* ==================================================================== */
/*  ОБРАБОТЧИК СОБЫТИЙ                                                  */
/* ==================================================================== */

static int handler(int type, int par1, int par2)
{
    switch (type) {

    case EVT_INIT:
        ui_load_fonts();
        load_config();
        if (mkdir_p(cfg_localdir) != 0)
            ylog("init: не удалось создать %s", cfg_localdir);
        ylog("init: устройство=%s платформа=%s прошивка=%s",
             GetDeviceModel(), GetHardwareType(), GetSoftwareVersion());
        {   /* Проверяем, что в папку вообще можно писать. */
            char probe[640];
            FILE *pf;
            snprintf(probe, sizeof probe, "%s/.ysync_probe", cfg_localdir);
            pf = fopen(probe, "wb");
            if (pf) {
                fputs("ok", pf);
                fclose(pf);
                remove(probe);
                ylog("init: папка %s доступна для записи", cfg_localdir);
            } else {
                ylog("init: папка %s НЕ доступна для записи", cfg_localdir);
            }
        }
        net_init();                  /* curl_global_init */
        break;

    case EVT_SHOW:
        ui_layout();
        ui_draw();
        if (!g_autostarted && g_nbooks == 0 && !g_busy) {
            g_autostarted = 1;       /* первый заход — сразу грузим список */
            start_job(JOB_LIST, -1);
        }
        return 1;

    case EVT_POINTERUP:
        /* Пока идёт работа, активна только кнопка «Отмена». */
        if (g_busy) {
            if (g_job_kind == JOB_DL && in_rect(par1, par2, &r_cancel)) {
                g_cancel = 1;
                button_draw(&r_cancel, "Отмена…", f_text, C_BTN_BG, C_BTN_TXT);
                PartialUpdate(r_cancel.x, r_cancel.y, r_cancel.w, r_cancel.h);
            }
            return 1;
        }

        if (in_rect(par1, par2, &r_menu)) {
            menu_open();
        } else if (in_rect(par1, par2, &r_refresh)) {
            g_status[0] = 0;
            start_job(JOB_LIST, -1);
        } else if (in_rect(par1, par2, &r_all)) {
            g_status[0] = 0;
            start_job(JOB_DL, -1);
        } else if (in_rect(par1, par2, &r_up)) {
            if (g_top > 0) { g_top--; ui_draw(); }
        } else if (in_rect(par1, par2, &r_down)) {
            int max_rows = (sh - BAR_H - TOOL_H - FOOT_H) / ROW_H;
            if (g_top + max_rows < g_nbooks) { g_top++; ui_draw(); }
        } else {
            /* Клик по строке: кнопка «Скачать» у новых книг либо
               «Открыть» у уже скачанных. */
            int list_y = BAR_H + TOOL_H;
            int max_rows = (sh - list_y - FOOT_H) / ROW_H;
            int i;
            for (i = 0; i < max_rows; i++) {
                int idx = g_top + i;
                irect rb;
                if (idx >= g_nbooks) break;
                rb.flags = 0;
                rb.w = BTN_W; rb.h = BTN_H;
                rb.x = sw - MARGIN - BTN_W;
                rb.y = list_y + i * ROW_H + (ROW_H - BTN_H) / 2;
                if (g_books[idx].is_dir || !in_rect(par1, par2, &rb))
                    continue;
                if (g_books[idx].downloaded) {
                    book_open(idx);       /* открыть в читалке */
                } else {
                    g_status[0] = 0;
                    start_job(JOB_DL, idx);
                }
                break;
            }
        }
        return 1;

    case EVT_KEYPRESS:
        if (g_busy) {
            if (par1 == IV_KEY_BACK || par1 == IV_KEY_HOME) g_cancel = 1;
            return 1;
        }
        if (par1 == IV_KEY_BACK || par1 == IV_KEY_HOME) {
            CloseApp();
        } else if (par1 == IV_KEY_MENU) {
            menu_open();
        } else if (par1 == IV_KEY_UP) {
            if (g_top > 0) { g_top--; ui_draw(); }
        } else if (par1 == IV_KEY_DOWN) {
            int max_rows = (sh - BAR_H - TOOL_H - FOOT_H) / ROW_H;
            if (g_top + max_rows < g_nbooks) { g_top++; ui_draw(); }
        } else if (par1 == IV_KEY_OK) {
            g_status[0] = 0;
            start_job(JOB_LIST, -1);
        }
        return 1;

    case EVT_ORIENTATION:
        ui_layout();
        ui_draw();
        return 1;

    case EVT_EXIT:
        ClearTimerByName(TIMER_JOB);
        save_config();
        net_cleanup();               /* curl_global_cleanup */
        ui_close_fonts();
        break;
    }

    return 0;
}

/* ==================================================================== */
/*  ТОЧКА ВХОДА                                                         */
/* ==================================================================== */

int main(int argc, char *argv[])
{
    (void)argc; (void)argv;
    InkViewMain(handler);
    return 0;
}
