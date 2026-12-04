#include "ui_screen_ota.h"

#include <stdio.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

static lv_obj_t *s_url;
static lv_obj_t *s_bar;
static lv_obj_t *s_status;
static lv_obj_t *s_src;
static lv_timer_t *s_timer;

static void on_scr_del(lv_event_t *e)
{
    (void)e;
    if (s_timer) { lv_timer_del(s_timer); s_timer = NULL; }
}

static void ota_tick(lv_timer_t *t)
{
    (void)t;
    uint8_t st = 0, pr = 0;
    hmi_can_get_ota(&st, &pr);
    lv_bar_set_value(s_bar, pr, LV_ANIM_OFF);
    static const char *names[] = {"ожидание", "запись", "готово", "ошибка"};
    lv_label_set_text_fmt(s_status, "OTA: %s · %u%%",
                          st < 4 ? names[st] : "?", (unsigned)pr);
    hmi_can_enqueue_cmd("{\"cmd\":\"ota_status\"}");
}

static void on_update(lv_event_t *e)
{
    (void)e;
    const char *path = lv_textarea_get_text(s_url);
    if (!path || !path[0]) {
        lv_label_set_text(s_status, "Укажите путь или URL");
        return;
    }
    if (lv_dropdown_get_selected(s_src) == 0) {
        lv_label_set_text(s_status, "Отправка файла с SD...");
        esp_err_t err = hmi_can_ota_file(path);
        lv_label_set_text(s_status, err == ESP_OK ? "Файл отправлен" : "Ошибка отправки");
        return;
    }
    char json[320];
    snprintf(json, sizeof(json), "{\"cmd\":\"ota_url\",\"url\":\"%s\"}", path);
    hmi_can_enqueue_cmd(json);
    lv_label_set_text(s_status, "Обновление запущено...");
}

static void on_check(lv_event_t *e)
{
    (void)e;
    hmi_can_enqueue_cmd("{\"cmd\":\"ota_status\"}");
    lv_label_set_text(s_status, "Запрос статуса...");
}

static void on_cancel(lv_event_t *e)
{
    (void)e;
    hmi_can_enqueue_cmd("{\"cmd\":\"ota_status\"}");
    lv_label_set_text(s_status, "Отмена: дождитесь статуса");
}

static void on_rollback(lv_event_t *e)
{
    (void)e;
    hmi_can_enqueue_cmd("{\"cmd\":\"ota_rollback\"}");
    lv_label_set_text(s_status, "Откат и перезагрузка...");
}

lv_obj_t *ui_screen_ota_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_gap(scr, 8, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "OTA ОБНОВЛЕНИЕ", "не отключайте питание");

    s_src = lv_dropdown_create(scr);
    lv_dropdown_set_options(s_src, "SD-карта\nWi-Fi URL");
    lv_obj_set_width(s_src, 240);
    lv_obj_set_style_text_font(s_src, &cyr_18, 0);
    lv_obj_set_style_bg_color(s_src, lv_color_hex(0x15202B), 0);

    s_url = lv_textarea_create(scr);
    lv_textarea_set_one_line(s_url, true);
    lv_textarea_set_text(s_url, "https://");
    lv_obj_set_width(s_url, LV_PCT(100));
    lv_obj_set_height(s_url, 52);
    lv_obj_set_style_text_font(s_url, &cyr_18, 0);
    lv_obj_set_style_bg_color(s_url, lv_color_hex(0x15202B), 0);
    lv_obj_set_style_text_color(s_url, lv_color_hex(0xE6EEF7), 0);

    s_bar = lv_bar_create(scr);
    lv_obj_set_width(s_bar, LV_PCT(100));
    lv_obj_set_height(s_bar, 28);
    lv_bar_set_range(s_bar, 0, 100);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x2A3B4C), 0);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x00E5FF), LV_PART_INDICATOR);

    s_status = ui_fut_label(scr, "Готов", &cyr_18, lv_color_hex(0x8FA3B8));

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРОВЕРИТЬ", on_check, 0x2A6E3B},
        {"ОБНОВИТЬ", on_update, 0x0E6E8C},
        {"ОТМЕНА", on_cancel, 0x8C6E0E},
        {"ОТКАТ", on_rollback, 0x8C2A2A},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_size(b, 145, 52);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_16, 0);
        lv_obj_center(l);
    }

    if (s_timer) { lv_timer_del(s_timer); s_timer = NULL; }
    lv_obj_add_event_cb(scr, on_scr_del, LV_EVENT_DELETE, NULL);
    s_timer = lv_timer_create(ota_tick, 1500, NULL);
    lv_scr_load(scr);
    return scr;
}