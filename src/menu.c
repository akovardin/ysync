/*
 * menu.c — встроенное меню приложения и ввод строк с клавиатуры.
 *
 * Системное меню InkView открывается вызовом OpenMenu(): мы передаём
 * массив пунктов main_menu[] и обработчик menu_on_select(). Строки,
 * начинающиеся с «@», система переводит на язык интерфейса.
 *
 * Ввод токена и имени папки — через системную клавиатуру OpenKeyboard();
 * её результат приходит в callback-функцию.
 */
#include "app.h"

#include <stdio.h>

/* Ключи пунктов меню. */
enum { M_REFRESH = 100, M_TOKEN, M_FOLDER, M_LOCALDIR, M_INSECURE, M_ABOUT, M_EXIT };

static imenu main_menu[] = {
    { ITEM_HEADER,    0,          APP_NAME,               NULL },
    { ITEM_ACTIVE,    M_REFRESH,  "Обновить список",      NULL },
    { ITEM_ACTIVE,    M_TOKEN,    "Токен…",               NULL },
    { ITEM_ACTIVE,    M_FOLDER,   "Папка на Диске…",      NULL },
    { ITEM_ACTIVE,    M_LOCALDIR, "Папка загрузки…",      NULL },
    { ITEM_ACTIVE,    M_INSECURE, "Проверка сертификата", NULL },
    { ITEM_SEPARATOR, 0,          NULL,                   NULL },
    { ITEM_ACTIVE,    M_ABOUT,    "О программе",          NULL },
    { ITEM_ACTIVE,    M_EXIT,     "@Exit",                NULL },
    { 0, 0, NULL, NULL }
};

/* Общий буфер для системной клавиатуры. Должен жить, пока открыт ввод:
   InkView держит указатель на него и callback читает его после закрытия. */
static char kbd_buf[512];

/* После ввода токена — сохраняем настройки и перечитываем список. */
static void on_token_entered(char *buf)
{
    if (buf && buf[0]) {
        snprintf(cfg_token, sizeof cfg_token, "%s", buf);
        save_config();
    }
    ui_draw();
    start_job(JOB_LIST, -1);
}

/* После ввода имени папки — сохраняем настройки и перечитываем список. */
static void on_folder_entered(char *buf)
{
    if (buf && buf[0]) {
        snprintf(cfg_folder, sizeof cfg_folder, "%s", buf);
        save_config();
    }
    ui_draw();
    start_job(JOB_LIST, -1);
}

/* После ввода папки загрузки — сохраняем настройки и обновляем список. */
static void on_localdir_entered(char *buf)
{
    if (buf && buf[0]) {
        snprintf(cfg_localdir, sizeof cfg_localdir, "%s", buf);
        save_config();
    }
    ui_draw();
    start_job(JOB_LIST, -1);
}

/* Открыть меню под кнопкой «Меню» в шапке. */
void menu_open(void)
{
    OpenMenu(main_menu, 0, r_menu.x, r_menu.y + r_menu.h, menu_on_select);
}

/* Обработчик выбранного пункта меню (его вызывает система). */
void menu_on_select(int index)
{
    char buf[512];

    switch (index) {
    case M_REFRESH:
        g_status[0] = 0;
        start_job(JOB_LIST, -1);
        break;

    case M_TOKEN:
        snprintf(kbd_buf, sizeof kbd_buf, "%s", cfg_token);
        OpenKeyboard("Токен Яндекс.Диска", kbd_buf, sizeof kbd_buf - 1,
                     KBD_NORMAL, on_token_entered);
        break;

    case M_FOLDER:
        snprintf(kbd_buf, sizeof kbd_buf, "%s", cfg_folder);
        OpenKeyboard("Папка на Яндекс.Диске", kbd_buf, sizeof kbd_buf - 1,
                     KBD_NORMAL, on_folder_entered);
        break;

    case M_LOCALDIR:
        snprintf(kbd_buf, sizeof kbd_buf, "%s", cfg_localdir);
        OpenKeyboard("Папка загрузки на читалке", kbd_buf, sizeof kbd_buf - 1,
                     KBD_NORMAL, on_localdir_entered);
        break;

    case M_INSECURE:
        cfg_insecure = !cfg_insecure;
        save_config();
        snprintf(buf, sizeof buf,
                 "Проверка TLS-сертификата: %s\n\n"
                 "Выключайте только если сертификаты на устройстве\n"
                 "устарели и загрузка не работает.",
                 cfg_insecure ? "выключена" : "включена");
        Message(ICON_INFORMATION, "Настройки", buf, 4000);
        break;

    case M_ABOUT:
        snprintf(buf, sizeof buf,
                 "ysync — книги с Яндекс.Диска.\n\n"
                 "Модель: %s\nПлатформа: %s\nПрошивка: %s\n\n"
                 "Папка на Диске: %s\nКуда сохраняем: %s\n\n"
                 "Журнал: %s",
                 GetDeviceModel(), GetHardwareType(), GetSoftwareVersion(),
                 cfg_folder, cfg_localdir, LOG_PATH);
        Message(ICON_INFORMATION, "О программе", buf, 8000);
        break;

    case M_EXIT:
        CloseApp();
        break;

    default:
        break;
    }
}
