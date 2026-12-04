#include "ui_screen_pid.h"

#include <stdio.h>
#include <stdlib.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

#define PID_FIELDS 7
static const char *FIELD_LABEL[PID_FIELDS] = {
    "Kp", "Ki", "Kd", "Уставка °C", "Выход мин %", "Выход макс %", "Период мс"
};
static const float MINV[PID_FIELDS] = { 0, 0, 0, 0, 0, 0, 50 };
static const float MAXV[PID_FIELDS] = { 1000, 1000, 10000, 150, 100, 100, 10000 };
static const int DECV[PID_FIELDS] = { 3, 3, 3, 1, 0, 0, 0 };
static float s_val[PID_FIELDS];
static lv_obj_t *s_ta[PID_FIELDS];
static lv_obj_t *s_status;
static lv_timer_t *s_at_timer;

static void at_tick(lv_timer_t *t)
{
    (void)t;
    float st;
    if (hmi_can_read_pid_field(8, &st) != ESP_OK) return;
    lv_label_set_text(s_status, st >= 2.0f ? "Автотюн: готово"
                              : st >= 1.0f ? "Автотюн: выполняется"
                                           : "Автотюн: ожидание");
}

static void on_scr_delete(lv_event_t *e)
{
    (void)e;
    if (s_at_timer) { lv_timer_del(s_at_timer); s_at_timer = NULL; }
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
}

static void on_field(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    ui_fut_edit_value(FIELD_LABEL[i], s_val[i], MINV[i], MAXV[i], DECV[i], "",
                      on_value_applied, (void *)(intptr_t)i);
}

static void on_apply(lv_event_t *e)
{
    (void)e;
    for (int i = 0; i < PID_FIELDS; i++) {
        char json[96];
        snprintf(json, sizeof(json),
                 "{\"cmd\":\"pid_set\",\"field\":%d,\"value\":%.*f}",
                 i, DECV[i], (double)s_val[i]);
        hmi_can_enqueue_cmd(json);
    }
    lv_label_set_text(s_status, "PID отправлен");
}

static void on_read(lv_event_t *e)
{
    (void)e;
    for (int i = 0; i < PID_FIELDS; i++) {
        float v;
        if (hmi_can_read_pid_field(i, &v) != ESP_OK) break;
        s_val[i] = v;
        show_value(i);
    }
    float st = 0.0f;
    if (hmi_can_read_pid_field(8, &st) == ESP_OK) {
        lv_label_set_text(s_status, st >= 2.0f ? "Автотюн: готово"
                                  : st >= 1.0f ? "Автотюн: выполняется"
                                               : "Автотюн: ожидание");
    } else {
        lv_label_set_text(s_status, "Прочитано с контроллера");
    }
}

static void on_autotune(lv_event_t *e) { (void)e; hmi_can_enqueue_cmd("{\"cmd\":\"pid_autotune_start\"}"); lv_label_set_text(s_status, "Автотюн: выполняется"); }
static void on_stop(lv_event_t *e)     { (void)e; hmi_can_enqueue_cmd("{\"cmd\":\"pid_autotune_stop\"}"); lv_label_set_text(s_status, "Автотюн остановлен"); }

static lv_obj_t *make_field(lv_obj_t *parent, const char *label, const char *def)
{
    lv_obj_t *col = lv_obj_create(parent);
    lv_obj_set_width(col, LV_PCT(48));
    lv_obj_set_height(col, 92);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 2, 0);

    lv_obj_t *l = ui_fut_label(col, label, &cyr_14, lv_color_hex(0x8FA3B8));
    lv_obj_t *ta = lv_textarea_create(col);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_accepted_chars(ta, "0123456789.-");
    lv_textarea_set_text(ta, def);
    lv_obj_set_width(ta, LV_PCT(100));
    lv_obj_set_height(ta, 48);
    lv_obj_set_style_text_font(ta, &cyr_20, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(0x15202B), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(0xE6EEF7), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(0x2A3B4C), 0);
    (void)l;
    return ta;
}

lv_obj_t *ui_screen_pid_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_gap(scr, 6, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "PID / АВТОТЮН", "ручной режим · T < 80 °C");

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);

    const char *defs[PID_FIELDS] = {"4.0", "0.2", "1.0", "78.0", "0", "100", "1000"};
    for (int i = 0; i < PID_FIELDS; i++) {
        s_ta[i] = make_field(grid, FIELD_LABEL[i], defs[i]);
        s_val[i] = (float)atof(defs[i]);
        lv_obj_clear_flag(s_ta[i], LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(s_ta[i], on_field, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        show_value(i);
    }

    s_status = ui_fut_label(scr, "Готов", &cyr_16, lv_color_hex(0x8FA3B8));

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 60);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРИМЕНИТЬ", on_apply, 0x0E6E8C},
        {"ЧИТАТЬ", on_read, 0x2A6E3B},
        {"АВТОТЮН", on_autotune, 0x8C6E0E},
        {"СТОП", on_stop, 0x8C2A2A},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 52);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_18, 0);
        lv_obj_center(l);
    }

    s_at_timer = lv_timer_create(at_tick, 2000, NULL);
    lv_obj_add_event_cb(scr, on_scr_delete, LV_EVENT_DELETE, NULL);

    lv_scr_load(scr);
    return scr;
}