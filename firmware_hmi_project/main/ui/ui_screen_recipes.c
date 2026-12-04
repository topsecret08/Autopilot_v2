#include "ui_screen_recipes.h"

#include <stdio.h>
#include <string.h>

#include "hmi_can.h"
#include "hmi_storage.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

static lv_obj_t *s_path;
static lv_obj_t *s_type;
static lv_obj_t *s_status;
static lv_obj_t *s_files;

static void on_file_select(lv_event_t *e)
{
    (void)e;
    char path[128];
    snprintf(path, sizeof(path), "/sdcard/recipes/%s", lv_dropdown_get_text(s_files));
    lv_textarea_set_text(s_path, path);
}

static void on_check_file(lv_event_t *e)
{
    (void)e;
    char buf[256];
    const char *path = lv_textarea_get_text(s_path);
    size_t n = hmi_storage_read_file(path, buf, sizeof(buf) - 1);
    if (n == 0) {
        lv_label_set_text(s_status, "Файл не найден или пуст");
        return;
    }
    buf[n] = '\0';
    char *nl = strchr(buf, '\n');
    if (nl) *nl = '\0';
    lv_label_set_text_fmt(s_status, "OK: %u байт · %.40s", (unsigned)n, buf);
}

static void on_send(lv_event_t *e)
{
    (void)e;
    const char *path = lv_textarea_get_text(s_path);
    if (!path || !path[0]) {
        lv_label_set_text(s_status, "Укажите путь к файлу");
        return;
    }
    uint8_t type = lv_dropdown_get_selected(s_type) == 1 ? 1 : 0; /* 0 JSON, 1 START */
    lv_label_set_text(s_status, "Отправка рецепта...");
    esp_err_t err = hmi_can_send_recipe(path, type, 8000);
    lv_label_set_text(s_status, err == ESP_OK ? "Рецепт отправлен" : "Ошибка отправки");
}

lv_obj_t *ui_screen_recipes_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_gap(scr, 10, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "РЕЦЕПТЫ", "CAN / Wi-Fi fallback");

    lv_obj_t *l = ui_fut_label(scr, "Путь к файлу на SD панели", &cyr_16, lv_color_hex(0x8FA3B8));
    (void)l;

    char names[32][64];
    int nfiles = hmi_storage_list_dir("/sdcard/recipes", names, 32);

    s_files = lv_dropdown_create(scr);
    if (nfiles > 0) {
        static char opts[32 * 64];
        opts[0] = '\0';
        for (int i = 0; i < nfiles; i++) {
            if (i) strncat(opts, "\n", sizeof(opts) - strlen(opts) - 1);
            strncat(opts, names[i], sizeof(opts) - strlen(opts) - 1);
        }
        lv_dropdown_set_options(s_files, opts);
    } else {
        lv_dropdown_set_options(s_files, "(SD-карта недоступна)");
    }
    lv_obj_set_width(s_files, 320);
    lv_obj_set_style_text_font(s_files, &cyr_16, 0);
    lv_obj_set_style_bg_color(s_files, lv_color_hex(0x15202B), 0);
    lv_obj_add_event_cb(s_files, on_file_select, LV_EVENT_VALUE_CHANGED, NULL);

    s_path = lv_textarea_create(scr);
    lv_textarea_set_one_line(s_path, true);
    lv_textarea_set_text(s_path, "/sdcard/recipes/last.json");
    lv_obj_set_width(s_path, LV_PCT(100));
    lv_obj_set_height(s_path, 56);
    lv_obj_set_style_text_font(s_path, &cyr_18, 0);
    lv_obj_set_style_bg_color(s_path, lv_color_hex(0x15202B), 0);
    lv_obj_set_style_text_color(s_path, lv_color_hex(0xE6EEF7), 0);
    lv_obj_t *kb = ui_fut_keyboard(scr, LV_KEYBOARD_MODE_TEXT_LOWER);
    ui_fut_keyboard_bind(kb, s_path);

    s_type = lv_dropdown_create(scr);
    lv_dropdown_set_options(s_type, "JSON (без старта)\nSTART (запуск)");
    lv_obj_set_width(s_type, 280);
    lv_obj_set_style_text_font(s_type, &cyr_18, 0);
    lv_obj_set_style_bg_color(s_type, lv_color_hex(0x15202B), 0);

    s_status = ui_fut_label(scr, "Готово", &cyr_16, lv_color_hex(0x8FA3B8));

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 60);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ПРОВЕРИТЬ", on_check_file, 0x2A6E3B},
        {"ОТПРАВИТЬ", on_send, 0x0E6E8C},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 52);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *lb = lv_label_create(b);
        lv_label_set_text(lb, acts[i].txt);
        lv_obj_set_style_text_font(lb, &cyr_18, 0);
        lv_obj_center(lb);
    }

    lv_scr_load(scr);
    return scr;
}