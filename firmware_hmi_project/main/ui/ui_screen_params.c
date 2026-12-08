/*
 * Экран «Параметры»: 11 общих параметров контроллера.
 *
 * Сетка 3 x 4 (ui_layout.h): 4 ряда по 70 px + ряд действий 56 px
 * укладываются в 480 px вместе с шапкой. Раньше было 11 строк по 32 px:
 * 519 px контента при 480 px экрана, поэтому ряд кнопок уезжал за нижнюю
 * границу, а подписи читались с трудом.
 *
 * Значение меняется по касанию ячейки: попап +/- с шагом 10^-decimals.
 */

#include "ui_screen_params.h"

#include <stdio.h>
#include <stdlib.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"
#include "ui_layout.h"
#include "ui_metrics.h"

#define N 11
#define COLS 3
#define ROW_H 70

static const char *IDS[N] = {
    "t_fix", "open_s", "close_s", "hysteresis", "decrement", "min_open",
    "heads_timer", "tails_end", "reflux", "power", "setpoint"
};
static const char *NAMES[N] = {
    "T фикс", "Открытие с", "Закрытие с", "Гистерезис", "Декремент %",
    "Мин. открытие с", "Таймер голов мин", "Конец хвостов °C",
    "Флегма", "Мощность %", "Уставка °C"
};
static const char *DEFS[N] = {
    "0.5", "3", "3", "0.5", "5", "2", "30", "95", "50", "60", "78"
};
static const float MINV[N] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static const float MAXV[N] = { 600, 6553.5f, 6553.5f, 20, 100, 600, 720, 120, 100, 100, 150 };
static const int DECV[N] = { 2, 1, 1, 2, 0, 1, 0, 2, 0, 1, 2 };

static float s_val[N];
static lv_obj_t *s_val_lbl[N];
static lv_obj_t *s_status;

static lv_color_t c_white, c_muted, c_cyan;

static void show_value(int i)
{
    if (!s_val_lbl[i]) return;
    char buf[24];
    snprintf(buf, sizeof(buf), "%.*f", DECV[i], (double)s_val[i]);
    lv_label_set_text(s_val_lbl[i], buf);
}

static void on_value_applied(float v, void *ud)
{
    int i = (int)(intptr_t)ud;
    if (i < 0 || i >= N) return;
    s_val[i] = v;
    show_value(i);
    if (s_status) {
        lv_label_set_text_fmt(s_status, "%s = %.*f", NAMES[i], DECV[i], (double)v);
    }
}

static void on_field(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    ui_fut_edit_value(NAMES[i], s_val[i], MINV[i], MAXV[i], DECV[i], "",
                      on_value_applied, (void *)(intptr_t)i);
}

static void refresh_values(void)
{
    for (int i = 0; i < N; i++) {
        float v;
        if (hmi_can_read_param(i, &v) != ESP_OK) break;
        s_val[i] = v;
        show_value(i);
    }
}

static void on_read(lv_event_t *e)
{
    (void)e;
    refresh_values();
    if (s_status) lv_label_set_text(s_status, "Прочитано с контроллера");
}

static void on_apply(lv_event_t *e)
{
    (void)e;
    for (int i = 0; i < N; i++) {
        char json[112];
        snprintf(json, sizeof(json),
                 "{\"cmd\":\"set_param\",\"param\":\"%s\",\"value\":%.*f}",
                 IDS[i], DECV[i], (double)s_val[i]);
        hmi_can_enqueue_cmd(json);
    }
    if (s_status) lv_label_set_text(s_status, "Параметры отправлены");
}

static void on_scr_delete(lv_event_t *e)
{
    (void)e;
    /* Попап ввода живёт на layer_top и может прийти позже: не оставляем
     * указатели на удалённые подписи. */
    for (int i = 0; i < N; i++) s_val_lbl[i] = NULL;
    s_status = NULL;
}

static lv_obj_t *make_row(lv_obj_t *grid)
{
    lv_obj_t *row = lv_obj_create(grid);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, ROW_H);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, UI_L_GAP, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

static lv_obj_t *make_cell(lv_obj_t *row, const char *caption,
                           lv_obj_t **value_out)
{
    lv_obj_t *cell = ui_fut_panel(row);
    lv_obj_set_flex_grow(cell, 1);
    lv_obj_set_height(cell, LV_PCT(100));
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(cell, 8, 0);
    lv_obj_set_style_pad_gap(cell, 2, 0);

    lv_obj_t *cap = ui_fut_label(cell, caption, &cyr_14, c_muted);
    lv_obj_set_width(cap, LV_PCT(100));
    lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);

    lv_obj_t *val = ui_fut_label(cell, "—", &cyr_20, c_cyan);
    lv_obj_set_width(val, LV_PCT(100));
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
    *value_out = val;
    return cell;
}

lv_obj_t *ui_screen_params_create(lv_event_cb_t on_back)
{
    c_white = lv_color_hex(UI_WHITE);
    c_muted = lv_color_hex(UI_MUTED_BLUE);
    c_cyan  = lv_color_hex(UI_NEON_CYAN);

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(scr, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(scr, UI_L_GAP, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_HMI_BG_DEEP), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    ui_fut_header(scr, "ПАРАМЕТРЫ", "11 общих · CAN");

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, UI_L_GAP, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *row = NULL;
    for (int i = 0; i < N; i++) {
        if (i % COLS == 0) row = make_row(grid);
        lv_obj_t *cell = make_cell(row, NAMES[i], &s_val_lbl[i]);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(cell, on_field, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    /* 12-я ячейка: статус последней операции */
    lv_obj_t *status_cell = make_cell(row, "СТАТУС", &s_status);
    lv_obj_set_flex_grow(status_cell, 1);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_status, "Готово");
    lv_obj_set_flex_grow(s_status, 1);

    for (int i = 0; i < N; i++) {
        s_val[i] = (float)strtof(DEFS[i], NULL);
        show_value(i);
    }

    lv_obj_t *actions = lv_obj_create(scr);
    lv_obj_set_width(actions, LV_PCT(100));
    lv_obj_set_height(actions, 56);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(actions, 0, 0);
    lv_obj_set_style_pad_all(actions, 0, 0);
    lv_obj_set_style_pad_gap(actions, UI_L_GAP, 0);
    lv_obj_clear_flag(actions, LV_OBJ_FLAG_SCROLLABLE);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРИМЕНИТЬ", on_apply, 0x0E6E8C},
        {"ЧИТАТЬ", on_read, 0x2A6E3B},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(actions);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 52);
        lv_obj_set_style_radius(b, 12, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = ui_fut_label(b, acts[i].txt, &cyr_18, c_white);
        lv_obj_center(l);
    }

    refresh_values();
    lv_obj_add_event_cb(scr, on_scr_delete, LV_EVENT_DELETE, NULL);
    lv_scr_load(scr);
    return scr;
}
