#include "ui_screen_profiles.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

#define SLOTS 8

static int s_slot;
static lv_obj_t *s_status;
static lv_obj_t *s_name_ta;
static lv_obj_t *s_slot_btn[SLOTS];
static lv_obj_t *s_slot_lbl[SLOTS];

static void send_cmd(const char *fmt, int slot)
{
    char json[96];
    snprintf(json, sizeof(json), fmt, slot);
    hmi_can_enqueue_cmd(json);
}

static void on_slot(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    s_slot = slot;
    for (int i = 0; i < SLOTS; i++) {
        lv_obj_set_style_border_color(s_slot_btn[i],
            lv_color_hex(i == slot ? 0x00E5FF : 0x2A3B4C), 0);
        lv_obj_set_style_border_width(s_slot_btn[i], i == slot ? 2 : 1, 0);
    }
    lv_label_set_text_fmt(s_status, "Выбран слот %d", slot + 1);
}

static void on_refresh(lv_event_t *e)
{
    (void)e;
    char name[33];
    if (hmi_can_profile_name(s_slot, name, sizeof(name)) == ESP_OK && name[0]) {
        lv_label_set_text(s_slot_lbl[s_slot], name);
        lv_label_set_text_fmt(s_status, "Слот %d: %s", s_slot + 1, name);
    } else {
        lv_label_set_text(s_status, "Слот пуст или нет ответа");
    }
}

static void on_list(lv_event_t *e)
{
    (void)e;
    for (int i = 0; i < SLOTS; i++) {
        char name[33];
        if (hmi_can_profile_name(i, name, sizeof(name)) != ESP_OK) break;
        if (name[0]) lv_label_set_text(s_slot_lbl[i], name);
    }
    int active = -1;
    if (hmi_can_profile_active(&active) == ESP_OK && active >= 0 && active < SLOTS) {
        for (int i = 0; i < SLOTS; i++)
            lv_obj_set_style_border_color(s_slot_btn[i],
                lv_color_hex(i == active ? 0x00C46A : 0x2A3B4C), 0);
        lv_label_set_text_fmt(s_status, "Список обновлён · активный слот %d", active + 1);
    } else {
        lv_label_set_text(s_status, "Список обновлён");
    }
}

static void on_rename(lv_event_t *e)
{
    (void)e;
    const char *name = lv_textarea_get_text(s_name_ta);
    if (!name || !name[0]) { lv_label_set_text(s_status, "Введите имя"); return; }
    char json[128];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"profile_rename\",\"slot\":%d,\"name\":\"%s\"}",
             s_slot, name);
    hmi_can_enqueue_cmd(json);
    lv_label_set_text(s_slot_lbl[s_slot], name);
    lv_label_set_text(s_status, "Имя отправлено");
}

static void on_save(lv_event_t *e)
{
    (void)e;
    const char *nm = lv_textarea_get_text(s_name_ta);
    char json[160];
    if (nm && nm[0]) {
        snprintf(json, sizeof(json),
                 "{\"cmd\":\"profile_save\",\"slot\":%d,\"name\":\"%s\"}", s_slot, nm);
        lv_label_set_text(s_slot_lbl[s_slot], nm);
    } else {
        snprintf(json, sizeof(json), "{\"cmd\":\"profile_save\",\"slot\":%d}", s_slot);
    }
    hmi_can_enqueue_cmd(json);
    lv_label_set_text(s_status, "Сохранение...");
}
static void on_load(lv_event_t *e)
{
    (void)e;
    esp_err_t err = hmi_can_profile_load(s_slot);
    if (err == ESP_OK) {
        int active = -1;
        hmi_can_profile_active(&active);
        for (int i = 0; i < SLOTS; i++)
            lv_obj_set_style_border_color(s_slot_btn[i],
                lv_color_hex(i == active ? 0x00C46A : 0x2A3B4C), 0);
        lv_label_set_text_fmt(s_status, "Профиль %d загружен", s_slot + 1);
    } else {
        lv_label_set_text(s_status, err == ESP_ERR_TIMEOUT ? "Нет ответа контроллера"
                                                           : "Ошибка загрузки профиля");
    }
}
static void on_delete_confirm(lv_event_t *e)
{
    lv_obj_t *mb = lv_event_get_current_target(e);
    const char *txt = lv_msgbox_get_active_btn_text(mb);
    if (txt && strcmp(txt, "Да") == 0) {
        send_cmd("{\"cmd\":\"profile_delete\",\"slot\":%d}", s_slot);
        lv_label_set_text(s_status, "Удаление...");
    }
    lv_msgbox_close(mb);
}

static void on_delete(lv_event_t *e)
{
    (void)e;
    static const char *btns[] = {"Да", "Нет", ""};
    lv_obj_t *mb = lv_msgbox_create(NULL, "Удалить профиль?",
                                    "Действие необратимо.", btns, true);
    lv_obj_add_event_cb(mb, on_delete_confirm, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_center(mb);
}

lv_obj_t *ui_screen_profiles_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_gap(scr, 8, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "ПРОФИЛИ", "8 слотов · NVS");

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);

    for (int i = 0; i < SLOTS; i++) {
        lv_obj_t *b = lv_btn_create(grid);
        lv_obj_set_size(b, 180, 70);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x15202B), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(0x2A3B4C), 0);
        lv_obj_add_event_cb(b, on_slot, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text_fmt(l, "Слот %d", i + 1);
        lv_obj_set_style_text_font(l, &cyr_20, 0);
        lv_obj_center(l);
        s_slot_btn[i] = b;
        s_slot_lbl[i] = l;
    }

    s_status = ui_fut_label(scr, "Выбран слот 1", &cyr_18, lv_color_hex(0x8FA3B8));

    s_name_ta = lv_textarea_create(scr);
    lv_textarea_set_one_line(s_name_ta, true);
    lv_textarea_set_max_length(s_name_ta, 32);
    lv_textarea_set_placeholder_text(s_name_ta, "Новое имя профиля");
    lv_obj_set_width(s_name_ta, LV_PCT(100));
    lv_obj_set_height(s_name_ta, 46);
    lv_obj_set_style_text_font(s_name_ta, &cyr_18, 0);
    lv_obj_set_style_bg_color(s_name_ta, lv_color_hex(0x15202B), 0);
    lv_obj_set_style_text_color(s_name_ta, lv_color_hex(0xE6EEF7), 0);
    lv_obj_t *kb = ui_fut_keyboard(scr, LV_KEYBOARD_MODE_TEXT_LOWER);
    ui_fut_keyboard_bind(kb, s_name_ta);

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 64);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; } acts[] = {
        {"СОХРАНИТЬ", on_save}, {"ЗАГРУЗИТЬ", on_load},
        {"СПИСОК", on_list}, {"ИМЯ", on_refresh},
        {"ИМЯ→", on_rename}, {"УДАЛИТЬ", on_delete}, {"НАЗАД", on_back},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 56);
        lv_obj_set_style_bg_color(b, lv_color_hex(i == 3 ? 0x2A3B4C : 0x0E6E8C), 0);
        lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_18, 0);
        lv_obj_center(l);
    }

    lv_scr_load(scr);
    return scr;
}