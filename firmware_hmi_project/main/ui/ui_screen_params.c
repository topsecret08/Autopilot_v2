#include "ui_screen_params.h"

#include <stdio.h>
#include <stdlib.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

#define N 11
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
static lv_obj_t *s_ta[N];
static lv_obj_t *s_status;

static void show_value(int i)
{
    char buf[24];
    snprintf(buf, sizeof(buf), "%.*f", DECV[i], (double)s_val[i]);
    lv_textarea_set_text(s_ta[i], buf);
}

static void on_value_applied(float v, void *ud)
{
    int i = (int)(intptr_t)ud;
    s_val[i] = v;
    show_value(i);
    lv_label_set_text_fmt(s_status, "%s = %.*f", NAMES[i], DECV[i], (double)v);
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
    lv_label_set_text(s_status, "Прочитано с контроллера");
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
    lv_label_set_text(s_status, "Параметры отправлены");
}

lv_obj_t *ui_screen_params_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 8, 0);
    lv_obj_set_style_pad_gap(scr, 2, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "ПАРАМЕТРЫ", "11 общих · CAN");

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, 1, 0);

    for (int i = 0; i < N; i++) {
        lv_obj_t *row = lv_obj_create(grid);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 32);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);

        lv_obj_t *l = lv_label_create(row);
        lv_label_set_text(l, NAMES[i]);
        lv_obj_set_style_text_font(l, &cyr_14, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0x8FA3B8), 0);
        lv_obj_set_width(l, 220);

        lv_obj_t *ta = lv_textarea_create(row);
        lv_textarea_set_one_line(ta, true);
        lv_textarea_set_accepted_chars(ta, "0123456789.-");
        lv_textarea_set_text(ta, DEFS[i]);
        lv_obj_set_height(ta, 30);
        lv_obj_set_width(ta, 160);
        lv_obj_set_style_text_font(ta, &cyr_16, 0);
        lv_obj_set_style_bg_color(ta, lv_color_hex(0x15202B), 0);
        lv_obj_set_style_text_color(ta, lv_color_hex(0xE6EEF7), 0);
        lv_obj_set_style_border_color(ta, lv_color_hex(0x2A3B4C), 0);
        s_ta[i] = ta;
        s_val[i] = (float)atof(DEFS[i]);
        lv_obj_clear_flag(ta, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(ta, on_field, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        show_value(i);
    }

    s_status = ui_fut_label(scr, "Готово", &cyr_14, lv_color_hex(0x8FA3B8));

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 52);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРИМЕНИТЬ", on_apply, 0x0E6E8C},
        {"ЧИТАТЬ", on_read, 0x2A6E3B},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 46);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_18, 0);
        lv_obj_center(l);
    }

    refresh_values();
    lv_scr_load(scr);
    return scr;
}