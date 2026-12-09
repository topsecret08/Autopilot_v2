/*
 * Экран «Режимы»: выбор одного из 9 режимов контроллера.
 * 8 канонических режимов — main/core/menu_tree.c; Габриэль — алиас
 * двойной перегонки, но поддерживается CAN-командой по отдельному type id.
 */

#include "ui_screen_modes.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_log.h"
#include "hmi_can.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"
#include "ui_generated.h"
#include "ui_metrics.h"
#include "ui_nav.h"

static const char *TAG = "hmi_modes";

typedef struct {
    const char *id;
    const char *title;
    const char *subtitle;
    ui_gen_screen_t screen;
} mode_entry_t;

/* Порядок и id совпадают с main/core/menu_tree.c и hmi_can.c. */
static const mode_entry_t s_modes[] = {
    { "distill", "Дистилляция", "Простой перегон",   UI_GEN_DASH_DISTILLATION },
    { "rectify", "Ректификация", "Колонна · отбор",  UI_GEN_DASH_RECTIFICATION },
    { "beer",    "Пивоварня",   "Затор · варка",     UI_GEN_DASH_BEER },
    { "pvk",     "ПВК",         "Подварка",          UI_GEN_DASH_PVK },
    { "nbk",     "НБК",         "Настаивание",       UI_GEN_DASH_NBK },
    { "vacuum",  "Вакуум",      "Вакуумная перегонка", UI_GEN_DASH_VACUUM },
    { "double",  "Двойная",     "Двойная перегонка", UI_GEN_DASH_DOUBLE },
    { "gabriel", "Габриэль",    "Метод Габриэля",   UI_GEN_DASH_DOUBLE },
    { "ferment", "Брожение",    "Термостат",         UI_GEN_DASH_FERMENTATION },
};

static lv_event_cb_t s_on_select;
static lv_color_t c_white, c_muted, c_cyan;

static void init_colors(void)
{
    c_white = lv_color_hex(UI_WHITE);
    c_muted = lv_color_hex(UI_MUTED_BLUE);
    c_cyan  = lv_color_hex(UI_NEON_CYAN);
}

static lv_obj_t *make_row(lv_obj_t *parent)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, 68);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_pad_gap(r, 10, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

static lv_obj_t *make_button(lv_obj_t *row, const char *title,
                             const char *subtitle, lv_event_cb_t cb,
                             void *user_data)
{
    lv_obj_t *b = ui_fut_panel(row);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, 68);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 6, 0);
    lv_obj_set_style_pad_gap(b, 2, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *lbl = ui_fut_label(b, title, &cyr_20, c_white);
    lv_obj_set_width(lbl, LV_PCT(100));
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    if (subtitle) {
        lv_obj_t *sub = ui_fut_label(b, subtitle, &cyr_14, c_muted);
        lv_obj_set_width(sub, LV_PCT(100));
        lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    }
    return b;
}

/* A short tap only opens the mode screen. Starting a process is a long press:
 * the old handler sent {"cmd":"start"} on the first touch, so a mis-tap
 * immediately started a run. */
static void on_mode_start_long(lv_event_t *e)
{
    const mode_entry_t *m = (const mode_entry_t *)lv_event_get_user_data(e);
    if (!m) return;

    char cmd[64];
    int n = snprintf(cmd, sizeof(cmd), "{\"cmd\":\"start\",\"mode\":\"%s\"}", m->id);
    if (n > 0 && (size_t)n < sizeof(cmd)) {
        esp_err_t err = hmi_can_enqueue_cmd(cmd);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "start %s rejected by CAN queue: %s",
                     m->id, esp_err_to_name(err));
        }
    }
}

static void on_mode_click(lv_event_t *e)
{
    const mode_entry_t *m = (const mode_entry_t *)lv_event_get_user_data(e);
    if (!m) return;

    /* Навигатор сам удалит экран «Режимы», когда загрузит следующий. */
    ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)m->screen });
}

static void on_nav_click(lv_event_t *e)
{
    ui_gen_screen_t screen = (ui_gen_screen_t)(intptr_t)lv_event_get_user_data(e);
    ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)screen });
}

/* Разгон: старт включает 2-й ТЭН и мощность разгона, стоп — снимает.
 * Пороги и мощность задаются параметрами контроллера. */
static void on_boost_click(lv_event_t *e)
{
    bool start = (bool)(intptr_t)lv_event_get_user_data(e);
    const char *cmd = start ? "{\"cmd\":\"boost\",\"action\":\"start\"}"
                            : "{\"cmd\":\"boost\",\"action\":\"stop\"}";
    esp_err_t err = hmi_can_enqueue_cmd(cmd);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "boost cmd rejected by CAN queue: %s",
                 esp_err_to_name(err));
    }
}

static void on_back_click(lv_event_t *e)
{
    (void)e;
    if (!ui_nav_back()) {
        ui_nav_show((ui_target_t){ UI_TARGET_GEN, UI_GEN_MAIN });
    }
}

lv_obj_t *ui_screen_modes_create(lv_event_cb_t on_select)
{
    s_on_select = on_select;
    init_colors();

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_gap(scr, 8, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_HMI_BG_DEEP), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    ui_fut_header(scr, "РЕЖИМЫ", "ВЫБОР ПРОЦЕССА");

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, 10, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);

    const size_t modes_count = sizeof(s_modes) / sizeof(s_modes[0]);
    for (size_t i = 0; i < modes_count; i += 3) {
        lv_obj_t *row = make_row(grid);
        for (size_t j = i; j < modes_count && j < i + 3; j++) {
            lv_obj_t *b = make_button(row, s_modes[j].title, s_modes[j].subtitle,
                                      on_mode_click, (void *)&s_modes[j]);
            lv_obj_add_event_cb(b, on_mode_start_long, LV_EVENT_LONG_PRESSED,
                                (void *)&s_modes[j]);
        }
    }

    /* Подготовка / Диагностика / Система раньше были недостижимы: их
     * update-функции вызываются телеметрией, но в навигации их не было. */
    lv_obj_t *nav_row = make_row(grid);
    lv_obj_set_height(nav_row, 46);
    static const struct {
        const char *title;
        const char *sub;
        ui_gen_screen_t screen;
    } nav[] = {
        { "ПОДГОТОВКА",  "проверка · промывка", UI_GEN_PREPARATION },
        { "ДИАГНОСТИКА", "CAN · гарды",         UI_GEN_DIAGNOSTICS },
        { "СИСТЕМА",     "версия · API",        UI_GEN_SYSTEM },
    };
    for (size_t i = 0; i < sizeof(nav) / sizeof(nav[0]); i++) {
        lv_obj_t *b = make_button(nav_row, nav[i].title, nav[i].sub, on_nav_click,
                                  (void *)(intptr_t)nav[i].screen);
        lv_obj_set_height(b, 46);
    }

    lv_obj_t *boost_row = make_row(grid);
    lv_obj_set_height(boost_row, 46);
    lv_obj_t *boost_on = make_button(boost_row, "РАЗГОН", "2-й ТЭН · мощность",
                                     on_boost_click, (void *)(intptr_t)1);
    lv_obj_set_height(boost_on, 46);
    lv_obj_t *boost_off = make_button(boost_row, "СТОП РАЗГОНА", "снять 2-й ТЭН",
                                      on_boost_click, (void *)(intptr_t)0);
    lv_obj_set_height(boost_off, 46);

    lv_obj_t *back_row = make_row(grid);
    lv_obj_set_height(back_row, 44);
    lv_obj_t *back = ui_fut_panel(back_row);
    lv_obj_set_flex_grow(back, 1);
    lv_obj_set_height(back, 44);
    lv_obj_set_style_border_color(back, c_cyan, 0);
    lv_obj_add_event_cb(back, on_back_click, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *back_lbl = ui_fut_label(back, "← НАЗАД В ГЛАВНОЕ МЕНЮ",
                                      &cyr_18, c_white);
    lv_obj_center(back_lbl);

    lv_scr_load(scr);
    return scr;
}
