#include "ui_screen_mode_settings.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

#define MODES 9
#define FIELDS 11

static const char *MODE_NAMES[MODES] = {
    "Ректификация", "Дистилляция", "Кубовая", "Пауза", "Промывка",
    "Охлаждение", "Разгон", "Отбор тела", "Завершение"
};
static const char *FIELD_NAMES[FIELDS] = {
    "Мощность %", "Отбор мл/мин", "Куб °C", "Колонна °C", "Дельта °C",
    "Стабилизация с", "Головы мин", "Головы мл", "Тело мл", "Порог конца", "Автопереход"
};
static const char *FIELD_DEF[FIELDS] = {
    "60", "1200", "78", "76", "1", "600", "30", "100", "1000", "95", "1"
};

static const float MINV[FIELDS] = { 0,0,0,0,0,0,0,0,0,0,0 };
static const float MAXV[FIELDS] = { 100,10000,200,200,200,7200,720,10000,200000,100,1 };
static const int DECV[FIELDS] = { 0,0,1,1,1,0,0,0,0,1,0 };

static int s_mode;
static float s_val[FIELDS];
static lv_obj_t *s_ta[FIELDS];
static lv_obj_t *s_status;

static void show_value(int i);

static void refresh_values(void)
{
    for (int i = 0; i < FIELDS; i++) {
        float v;
        if (hmi_can_read_mode_field(s_mode, i, &v) != ESP_OK) break;
        s_val[i] = v;
        show_value(i);
    }
}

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
    lv_label_set_text(s_status, "Изменено (не сохранено)");
}

static void on_field(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    ui_fut_edit_value(FIELD_NAMES[i], s_val[i], MINV[i], MAXV[i], DECV[i], "",
                      on_value_applied, (void *)(intptr_t)i);
}

static void on_mode(lv_event_t *e)
{
    s_mode = (int)(intptr_t)lv_event_get_user_data(e);
    lv_label_set_text_fmt(s_status, "Режим: %s", MODE_NAMES[s_mode]);
    refresh_values();
}

static void on_apply(lv_event_t *e)
{
    (void)e;
    for (int i = 0; i < FIELDS; i++) {
        char json[128];
        snprintf(json, sizeof(json),
                 "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,\"value\":%.*f}",
                 s_mode, i, DECV[i], (double)s_val[i]);
        hmi_can_enqueue_cmd(json);
    }
    lv_label_set_text(s_status, "Сохранено");
}

static void on_copy(lv_event_t *e)
{
    (void)e;
    int src = (s_mode + MODES - 1) % MODES;
    char json[96];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"mode_settings_copy\",\"src\":%d,\"dst\":%d}", src, s_mode);
    hmi_can_enqueue_cmd(json);
    lv_label_set_text_fmt(s_status, "Копия из %s", MODE_NAMES[src]);
}

static void on_reset(lv_event_t *e)
{
    (void)e;
    char json[80];
    snprintf(json, sizeof(json), "{\"cmd\":\"mode_settings_reset\",\"mode\":%d}", s_mode);
    hmi_can_enqueue_cmd(json);
    lv_label_set_text(s_status, "Сброс к умолчанию");
}

lv_obj_t *ui_screen_mode_settings_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(scr, 10, 0);
    lv_obj_set_style_pad_gap(scr, 10, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    /* Слева — список 9 режимов. */
    lv_obj_t *left = lv_obj_create(scr);
    lv_obj_set_width(left, 220);
    lv_obj_set_height(left, LV_PCT(100));
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(left, 4, 0);
    lv_obj_set_style_pad_gap(left, 4, 0);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);

    for (int i = 0; i < MODES; i++) {
        lv_obj_t *b = lv_btn_create(left);
        lv_obj_set_width(b, LV_PCT(100));
        lv_obj_set_height(b, 40);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x15202B), 0);
        lv_obj_add_event_cb(b, on_mode, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, MODE_NAMES[i]);
        lv_obj_set_style_text_font(l, &cyr_14, 0);
        lv_obj_center(l);
    }

    /* Справа — поля и кнопки. */
    lv_obj_t *right = lv_obj_create(scr);
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_height(right, LV_PCT(100));
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(right, 4, 0);
    lv_obj_set_style_pad_gap(right, 4, 0);
    lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(right, 0, 0);

    s_status = ui_fut_label(right, "Режим: Ректификация", &cyr_16, lv_color_hex(0x8FA3B8));

    lv_obj_t *grid = lv_obj_create(right);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, 2, 0);

    for (int i = 0; i < FIELDS; i++) {
        lv_obj_t *row = lv_obj_create(grid);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 42);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);

        lv_obj_t *l = lv_label_create(row);
        lv_label_set_text(l, FIELD_NAMES[i]);
        lv_obj_set_style_text_font(l, &cyr_14, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0x8FA3B8), 0);
        lv_obj_set_width(l, 160);

        lv_obj_t *ta = lv_textarea_create(row);
        lv_textarea_set_one_line(ta, true);
        lv_textarea_set_accepted_chars(ta, "0123456789.-");
        lv_textarea_set_text(ta, FIELD_DEF[i]);
        lv_obj_set_height(ta, 38);
        lv_obj_set_flex_grow(ta, 1);
        lv_obj_set_style_text_font(ta, &cyr_16, 0);
        lv_obj_set_style_bg_color(ta, lv_color_hex(0x15202B), 0);
        lv_obj_set_style_text_color(ta, lv_color_hex(0xE6EEF7), 0);
        lv_obj_set_style_border_color(ta, lv_color_hex(0x2A3B4C), 0);
        s_ta[i] = ta;
        s_val[i] = (float)atof(FIELD_DEF[i]);
        lv_obj_clear_flag(ta, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(ta, on_field, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        show_value(i);
    }

    lv_obj_t *row = lv_obj_create(right);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 56);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРИМЕНИТЬ", on_apply, 0x0E6E8C},
        {"КОПИЯ", on_copy, 0x2A6E3B},
        {"СБРОС", on_reset, 0x8C2A2A},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 50);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_16, 0);
        lv_obj_center(l);
    }

    refresh_values();
    lv_scr_load(scr);
    return scr;
}