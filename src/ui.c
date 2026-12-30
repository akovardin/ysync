/*
 * ui.c — вся отрисовка и геометрия экрана.
 *
 * Экран состоит из шапки, панели инструментов, списка книг и нижней
 * панели с листанием. Поверх списка рисуется панель прогресса (ui_draw_panel).
 *
 * Всё рисуется в off-screen буфер и выводится на экран только по команде
 * FullUpdate() (полный кадр) или PartialUpdate(x,y,w,h) (область).
 */
#include "app.h"

#include <stdio.h>

void ui_load_fonts(void)
{
    f_title = OpenFont(DEFAULTFONTB, 32, 1);
    f_text  = OpenFont(DEFAULTFONT, 30, 1);
    f_small = OpenFont(DEFAULTFONT, 24, 1);
    f_bold  = OpenFont(DEFAULTFONTB, 30, 1);
}

void ui_close_fonts(void)
{
    if (f_title) CloseFont(f_title);
    if (f_text)  CloseFont(f_text);
    if (f_small) CloseFont(f_small);
    if (f_bold)  CloseFont(f_bold);
}

void ui_layout(void)
{
    int ph;

    sw = ScreenWidth();
    sh = ScreenHeight();

    /* Системная панель (статусная строка) занимает сверху PanelHeight().
       При включённой панели прошивка САМА сдвигает кадр приложения вниз на
       её высоту (PanelHeightFBOffset() == PanelHeight()), т. е. координата
       y=0 у нас — это уже первая строка ПОД панелью. Поэтому свой отступ
       добавлять НЕЛЬЗЯ (иначе интерфейс уедет вдвое ниже), а доступную
       высоту надо ограничить sh - PanelHeight(): всё, что нарисовано ниже,
       прошивка «заворачивает» наверх и перекрывает статусную строку. */
    ph = PanelHeight();
    if (ph < 0) ph = 0;
    ui_top = 0;
    ui_h = sh - ph;
    if (ui_h <= 0) ui_h = sh;

    r_menu.flags = 0;
    r_menu.w = 150; r_menu.h = 48;
    r_menu.x = sw - MARGIN - r_menu.w;
    r_menu.y = ui_top + (BAR_H - r_menu.h) / 2;

    r_refresh.flags = 0;
    r_refresh.w = 260; r_refresh.h = 60;
    r_refresh.x = MARGIN;
    r_refresh.y = ui_top + BAR_H + (TOOL_H - r_refresh.h) / 2;

    r_all.flags = 0;
    r_all.w = 300; r_all.h = 60;
    r_all.x = MARGIN + r_refresh.w + 12;
    r_all.y = r_refresh.y;

    r_down.flags = 0;
    r_down.w = 90; r_down.h = 52;
    r_down.x = sw - MARGIN - r_down.w;
    r_down.y = ui_top + ui_h - FOOT_H + (FOOT_H - r_down.h) / 2;

    r_up.flags = 0;
    r_up.w = 90; r_up.h = 52;
    r_up.x = r_down.x - 12 - r_up.w;
    r_up.y = r_down.y;

    panel_w = sw - 2 * MARGIN - 120;
    panel_h = 320;
    panel_x = (sw - panel_w) / 2;
    panel_y = ui_top + (ui_h - panel_h) / 2;

    r_cancel.flags = 0;
    r_cancel.w = 240; r_cancel.h = 64;
    r_cancel.x = panel_x + (panel_w - r_cancel.w) / 2;
    r_cancel.y = panel_y + panel_h - r_cancel.h - 24;
}

/* ==================================================================== */
/*  ПАГИНАЦИЯ СПИСКА                                                     */
/* ==================================================================== */

/* Сколько строк помещается в области списка (минимум одна). */
int ui_rows_visible(void)
{
    int n = (ui_h - BAR_H - TOOL_H - FOOT_H) / ROW_H;
    return n > 0 ? n : 1;
}

/* Всего страниц (минимум одна — даже если список пуст). */
int ui_page_count(void)
{
    int r = ui_rows_visible();
    if (g_nbooks <= 0) return 1;
    return (g_nbooks + r - 1) / r;
}

/* Текущая страница, нумерация с 1. */
int ui_page_cur(void)
{
    return g_top / ui_rows_visible() + 1;
}

/* Перейти на страницу (нумерация с 1); значение приводится к допустимому. */
void ui_page_set(int page)
{
    int r = ui_rows_visible();
    int pages = ui_page_count();
    if (page < 1) page = 1;
    if (page > pages) page = pages;
    g_top = (page - 1) * r;
    ui_draw();
}

void ui_page_prev(void)
{
    ui_page_set(ui_page_cur() - 1);
}

void ui_page_next(void)
{
    ui_page_set(ui_page_cur() + 1);
}

static void draw_header(void)
{
    FillArea(0, ui_top, sw, BAR_H, C_BAR);
    DrawLine(0, ui_top + BAR_H - 1, sw, ui_top + BAR_H - 1, C_LINE);

    SetFont(f_title, C_ACCENT);
    DrawTextRect(MARGIN, ui_top, sw / 2, BAR_H, APP_NAME,
                 ALIGN_LEFT | VALIGN_MIDDLE);

    /* Заряд батареи здесь не рисуем: его показывает системная панель
       (статусная строка) сверху. */
    button_draw(&r_menu, "Меню", f_small, C_BAR, C_FG);
}

/* Треугольная «стрелка» (вверх/вниз), нарисованная построчно через
   FillArea. Не зависит от того, есть ли нужный глиф ▲/▼ в шрифте. */
static void draw_tri(int cx, int top, int w, int h, int up, int color)
{
    int i, ww;
    for (i = 0; i < h; i++) {
        ww = up ? (w * (i + 1) / h) : (w * (h - i) / h);
        if (ww < 1) ww = 1;
        FillArea(cx - ww / 2, top + i, ww, 1, color);
    }
}

static void draw_row(int idx, int y)
{
    book_t *b = &g_books[idx];
    irect rd, rb;
    char sz[48];

    rd.flags = 0;
    rd.x = MARGIN; rd.y = y;
    rd.w = sw - 2 * MARGIN; rd.h = ROW_H;
    FillAreaRect(&rd, (idx & 1) ? C_ROW_ALT : C_BG);
    DrawLine(rd.x, rd.y + rd.h - 1, rd.x + rd.w, rd.y + rd.h - 1, C_LINE);

    rb.flags = 0;
    rb.w = BTN_W; rb.h = BTN_H;
    rb.x = sw - MARGIN - BTN_W;
    rb.y = y + (ROW_H - BTN_H) / 2;

    if (b->is_dir) {
        SetFont(f_small, C_MUTED);
        DrawTextRect(rb.x, rb.y, rb.w, rb.h, "папка",
                     ALIGN_CENTER | VALIGN_MIDDLE);
    } else if (b->downloaded) {
        button_draw(&rb, "Открыть", f_small, C_OK, C_BTN_TXT);
    } else {
        button_draw(&rb, "Скачать", f_small, C_BTN_BG, C_BTN_TXT);
    }

    SetFont(f_text, C_FG);
    DrawTextRect(MARGIN + 14, y + 8,
                 rb.x - MARGIN - 28, ROW_H - 44,
                 b->name, ALIGN_LEFT | VALIGN_TOP);

    if (!b->is_dir) {
        fmt_size(b->size, sz, sizeof sz);
        SetFont(f_small, C_MUTED);
        DrawTextRect(MARGIN + 14, y + ROW_H - 36,
                     rb.x - MARGIN - 28, 28,
                     sz, ALIGN_LEFT | VALIGN_TOP);
    }
}

static void draw_list(void)
{
    int list_y = ui_top + BAR_H + TOOL_H;
    int list_h = ui_h - BAR_H - TOOL_H - FOOT_H;
    int foot_y = ui_top + ui_h - FOOT_H;
    int r = ui_rows_visible();
    int pages = ui_page_count();
    int page = ui_page_cur();
    int first, last, i;
    char info[128], info2[128];

    /* Держим начало списка строго на границе страницы. */
    if (page > pages) page = pages;
    if (page < 1) page = 1;
    g_top = (page - 1) * r;
    first = g_top;
    last  = g_top + r;
    if (last > g_nbooks) last = g_nbooks;

    FillArea(0, list_y, sw, list_h, C_BG);

    if (g_nbooks == 0) {
        SetFont(f_text, C_MUTED);
        DrawTextRect(0, list_y, sw, list_h,
                     "Список пуст.\nНажмите «Обновить».",
                     ALIGN_CENTER | VALIGN_MIDDLE);
    }

    for (i = 0; i < r; i++) {
        int idx = g_top + i;
        if (idx >= g_nbooks) break;
        draw_row(idx, list_y + i * ROW_H);
    }

    /* Нижняя панель: постраничное листание и счётчики. */
    FillArea(0, foot_y, sw, FOOT_H, C_BAR);
    DrawLine(0, foot_y, sw, foot_y, C_LINE);

    snprintf(info, sizeof info, "Стр. %d из %d", page, pages);
    SetFont(f_small, C_FG);
    DrawTextRect(MARGIN, foot_y, 260, FOOT_H, info,
                 ALIGN_LEFT | VALIGN_MIDDLE);

    {
        int x2 = MARGIN + 260;
        int w2 = r_up.x - 8 - x2;      /* сколько места до кнопок */
        if (g_nbooks > 0 && w2 > 0) {
            snprintf(info2, sizeof info2, "книги %d-%d из %d",
                     first + 1, last, g_nbooks);
            SetFont(f_small, C_MUTED);
            DrawTextRect(x2, foot_y, w2, FOOT_H, info2,
                         ALIGN_LEFT | VALIGN_MIDDLE);
        }
    }

    /* Кнопки листания. Треугольники рисуем сами (draw_tri): системный
       шрифт может не содержать глифов «▲»/«▼». Стрелка «гаснет» на
       первой/последней странице. */
    button_draw(&r_up, "", f_text, C_BAR, C_FG);
    draw_tri(r_up.x + r_up.w / 2, r_up.y + (r_up.h - 20) / 2, 34, 20, 1,
             page > 1 ? C_FG : C_LINE);
    button_draw(&r_down, "", f_text, C_BAR, C_FG);
    draw_tri(r_down.x + r_down.w / 2, r_down.y + (r_down.h - 20) / 2, 34, 20, 0,
             page < pages ? C_FG : C_LINE);
}

void ui_draw(void)
{
    /* Чистим только область приложения (0…ui_h) — системную панель
       (статусную строку) не задеваем. */
    FillArea(0, ui_top, sw, ui_h, C_BG);
    draw_header();

    button_draw(&r_refresh, "Обновить", f_text, C_BTN_BG, C_BTN_TXT);
    button_draw(&r_all, "Скачать все", f_text, C_BTN_BG, C_BTN_TXT);

    draw_list();

    {
        char info[360];
        if (g_status[0])
            snprintf(info, sizeof info, "%s", g_status);
        else
            snprintf(info, sizeof info, "Сохранение в: %s", cfg_localdir);
        SetFont(f_small, C_MUTED);
        DrawTextRect(r_all.x + r_all.w + 20, ui_top + BAR_H,
                     sw - (r_all.x + r_all.w) - 20 - MARGIN, TOOL_H,
                     info, ALIGN_LEFT | VALIGN_MIDDLE);
    }

    /* Панель (статусная строка) рисуется в наш же буфер, поэтому перед
       выводом кадра просим систему перерисовать её поверх: иначе заряд,
       Wi-Fi и часы могут остаться стёртыми. */
    DrawPanel(NULL, NULL, NULL, -1);
    FullUpdate();
}

/* Панель прогресса/статуса поверх списка. */
void ui_draw_panel(void)
{
    irect r;
    char line[300];

    r.flags = 0;
    r.x = panel_x; r.y = panel_y; r.w = panel_w; r.h = panel_h;
    FillAreaRect(&r, C_PANEL);
    DrawRect(r.x, r.y, r.w, r.h, C_ACCENT);
    DrawRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, C_ACCENT);

    if (g_job_kind == JOB_LIST) {
        SetFont(f_text, C_FG);
        DrawTextRect(panel_x, panel_y + 20, panel_w, 60,
                     "Загрузка списка…", ALIGN_CENTER | VALIGN_MIDDLE);
        PartialUpdate(panel_x, panel_y, panel_w, panel_h);
        return;
    }

    /* скачивание */
    snprintf(line, sizeof line, "%s", g_dl_name[0] ? g_dl_name : "…");
    SetFont(f_text, C_FG);
    DrawTextRect(panel_x + 20, panel_y + 16, panel_w - 40, 80,
                 line, ALIGN_CENTER | VALIGN_MIDDLE);

    if (g_dl_total_n > 1) {
        snprintf(line, sizeof line, "Книга %d из %d",
                 g_dl_done + 1, g_dl_total_n);
        SetFont(f_small, C_MUTED);
        DrawTextRect(panel_x, panel_y + 96, panel_w, 30, line,
                     ALIGN_CENTER | VALIGN_MIDDLE);
    }

    /* полоса прогресса */
    {
        int bx = panel_x + 30, by = panel_y + 140, bw = panel_w - 60, bh = 26;
        int filled = 0;
        char pct[64];
        if (g_dl_size > 0)
            filled = (int)((double)bw * (double)g_dl_got / (double)g_dl_size);
        if (filled < 0) filled = 0;
        if (filled > bw) filled = bw;

        FillArea(bx, by, bw, bh, C_BG);
        DrawRect(bx, by, bw, bh, C_LINE);
        FillArea(bx + 1, by + 1, filled > 1 ? filled - 1 : 0, bh - 2, C_ACCENT);

        {
            char a[24], b[24];
            fmt_size(g_dl_got, a, sizeof a);
            if (g_dl_size > 0) {
                fmt_size(g_dl_size, b, sizeof b);
                snprintf(pct, sizeof pct, "%ld%%   %s из %s",
                         (long)(100 * g_dl_got / g_dl_size), a, b);
            } else {
                snprintf(pct, sizeof pct, "%s", a);
            }
        }
        SetFont(f_small, C_FG);
        DrawTextRect(panel_x, by + bh + 8, panel_w, 30, pct,
                     ALIGN_CENTER | VALIGN_MIDDLE);
    }

    button_draw(&r_cancel, g_cancel ? "Отмена…" : "Отмена", f_text,
                C_BTN_BG, C_BTN_TXT);

    PartialUpdate(panel_x, panel_y, panel_w, panel_h);
}
