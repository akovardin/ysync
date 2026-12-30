/*
 * app.h — общие типы, константы и состояние приложения ysync.
 *
 * Каждый модуль видит здесь только то, что ему нужно; реализация лежит
 * в отдельных .c-файлах:
 *
 *   state.c   — определения общего состояния (глобальные переменные);
 *   util.c    — мелкие утилиты (прямоугольники, «кнопка», размеры);
 *   json.c    — крошечный разбор ответов Яндекс.Диска;
 *   config.c  — загрузка/сохранение настроек;
 *   yadisk.c  — сеть (libcurl) и фоновые задачи;
 *   book.c    — открытие скачанной книги во встроенной читалке;
 *   ui.c      — отрисовка экрана;
 *   menu.c    — встроенное меню и ввод строк;
 *   log.c     — запись хода работы в /mnt/ext1/system/config/ysync.log;
 *   main.c    — обработчик событий и точка входа.
 */
#ifndef YSYNC_APP_H
#define YSYNC_APP_H

#include <inkview.h>
#include <stddef.h>

/* ==================================================================== */
/*  НАСТРОЙКИ                                                           */
/* ==================================================================== */

#define APP_NAME       "ysync"
#define APP_TITLE      "Книги с Яндекс.Диска"

#define CONFIG_DIR     "/mnt/ext1/system/config"
#define CONFIG_PATH    CONFIG_DIR "/ysync.cfg"
#define LOG_PATH       CONFIG_DIR "/ysync.log"

/* Куда складываем скачанные книги. По умолчанию —
   /mnt/ext1/Downloads/yandex: библиотека читалки сканирует папку Downloads
   (и её подпапки), поэтому книги сразу появляются в «Библиотеке», а мы не
   смешиваем их с остальными загрузками. Путь можно поменять в меню
   («Папка загрузки…»). */
#define DEFAULT_LOCAL_DIR "/mnt/ext1/Downloads/yandex"

#define DEFAULT_FOLDER "pocketbook"

/* Секреты (OAuth-токен) в репозитории не хранятся: они лежат в
   src/secrets.h, который добавлен в .gitignore (шаблон — secrets.h.example).
   Если файла нет — собирается пустой токен, его можно ввести на читалке
   в меню «Токен…». */
#if defined(__has_include)
#  if __has_include("secrets.h")
#    include "secrets.h"
#  endif
#endif
#ifndef DEFAULT_TOKEN
#define DEFAULT_TOKEN  ""
#endif

#define API_RES        "https://cloud-api.yandex.net/v1/disk/resources"
#define PAGE_LIMIT     200
#define MAX_BOOKS      512

#define TIMER_JOB      "ysync.job"
#define JOB_TICK_MS    350

/* Палитра (Kaleido 3 покажет цвет, ч/б модели — градации серого). */
#define C_BG           WHITE
#define C_FG           BLACK
#define C_MUTED        0x00808080
#define C_BAR          0x00ECECEC
#define C_LINE         0x00A0A0A0
#define C_ACCENT       0x001F6FBF
#define C_BTN_BG       0x001F6FBF
#define C_BTN_TXT      WHITE
#define C_OK           0x001E8E3E
#define C_ROW_ALT      0x00F6F6F6
#define C_PANEL        0x00FFFFFF

/* Геометрия. */
#define MARGIN         16
#define BAR_H          76
#define TOOL_H         88
#define FOOT_H         76
#define ROW_H          116
#define BTN_W          200
#define BTN_H          64

/* ==================================================================== */
/*  ТИПЫ                                                                */
/* ==================================================================== */

typedef struct {
    char name[256];      /* имя файла */
    char path[512];      /* полный путь на Диске (disk:/...) */
    long size;           /* размер, байт */
    int  is_dir;         /* 1 — папка */
    int  downloaded;     /* 1 — файл уже есть локально */
} book_t;

typedef enum { JOB_NONE = 0, JOB_LIST, JOB_DL } job_kind_t;
typedef enum { RES_NONE = 0, RES_OK, RES_ERR, RES_CANCEL } job_res_t;

/* ==================================================================== */
/*  ОБЩЕЕ СОСТОЯНИЕ (определено в state.c)                              */
/* ==================================================================== */

/* Шрифты. */
extern ifont *f_title, *f_text, *f_small, *f_bold;

/* Настройки. */
extern char cfg_token[512];
extern char cfg_folder[256];
extern char cfg_localdir[256];
extern int  cfg_insecure;

/* Список книг. */
extern book_t g_books[MAX_BOOKS];
extern int    g_nbooks;
extern int    g_top;              /* индекс первой строки текущей страницы */

/* Фоновая задача. */
extern volatile int        g_busy;
extern volatile job_kind_t g_job_kind;
extern volatile job_res_t  g_job_res;
extern volatile int        g_cancel;
extern char g_status[256];
extern int  g_autostarted;

/* Прогресс скачивания. */
extern volatile int  g_dl_index;
extern volatile int  g_dl_done;
extern volatile int  g_dl_total_n;
extern volatile long g_dl_got;
extern volatile long g_dl_size;
extern char g_dl_name[256];
extern char g_dl_err[256];

/* Геометрия экрана и «горячие» зоны. */
extern int  sw, sh;
extern int  ui_top;   /* отступ сверху под системную панель (статусную строку) */
extern int  ui_h;     /* высота области приложения (без системной панели) */
extern irect r_menu, r_refresh, r_all, r_up, r_down, r_cancel;
extern int   panel_x, panel_y, panel_w, panel_h;

/* ==================================================================== */
/*  util.c                                                              */
/* ==================================================================== */
int  in_rect(int x, int y, const irect *r);
void button_draw(const irect *r, const char *label, ifont *f, int bg, int fg);
void fmt_size(long b, char *out, size_t n);
int  file_exists(const char *p);
long file_size(const char *p);
int  mkdir_p(const char *path);

/* ==================================================================== */
/*  state.c                                                             */
/* ==================================================================== */
void refresh_downloaded(void);

/* ==================================================================== */
/*  json.c                                                              */
/* ==================================================================== */
const char *jskip(const char *p);
const char *jstr(const char *p, char *out, size_t outsz);
const char *jfield(const char *p, const char *key);
const char *jmatch(const char *p);
int  jget(const char *obj, const char *key, char *out, size_t outsz);
long jget_long(const char *obj, const char *key, long deflt);
const char *jitems(const char *json);

/* ==================================================================== */
/*  book.c                                                              */
/* ==================================================================== */
int  book_path(int idx, char *out, size_t n);   /* путь к скачанной книге */
int  book_open(int idx);                        /* открыть в читалке */

/* ==================================================================== */
/*  config.c                                                            */
/* ==================================================================== */
void load_config(void);
void save_config(void);

/* ==================================================================== */
/*  yadisk.c                                                            */
/* ==================================================================== */
void net_init(void);
void net_cleanup(void);
void start_job(job_kind_t kind, int idx);   /* idx = -1 -> «всё» */
void job_tick(void);

/* ==================================================================== */
/*  ui.c                                                                */
/* ==================================================================== */
void ui_load_fonts(void);
void ui_close_fonts(void);
void ui_layout(void);
void ui_draw(void);
void ui_draw_panel(void);

/* Постраничная навигация по списку книг. */
int  ui_rows_visible(void);   /* сколько строк помещается на экране */
int  ui_page_count(void);     /* всего страниц */
int  ui_page_cur(void);       /* текущая страница (нумерация с 1) */
void ui_page_set(int page);   /* перейти на страницу (нумерация с 1) */
void ui_page_prev(void);      /* страница назад */
void ui_page_next(void);      /* страница вперёд */

/* ==================================================================== */
/*  menu.c                                                              */
/* ==================================================================== */
void menu_open(void);
void menu_on_select(int index);

/* ==================================================================== */
/*  log.c                                                               */
/* ==================================================================== */
void ylog(const char *fmt, ...);

#endif /* YSYNC_APP_H */
