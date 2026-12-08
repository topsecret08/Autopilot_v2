/*
 * Экран «Режимы»: выбор одного из 8 режимов контроллера.
 * Набор и порядок id совпадают с /api/hardware (hw_profile_json) и
 * main/core/menu_tree.c. Сетка 4x2, как в наброске HMI.
 * «Габриэль» — CAN-алиас двойной перегонки, своей плитки не имеет;
 * команда start с mode=gabriel по-прежнему принимается (hmi_can.c).
 */

#include "ui_screen_modes.h"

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

/* Порядок и id совпадают с /api/hardware и main/core/menu_tree.c. */
static const mode_entry_t s_modes[] = {
    { "distill", "Дистилляция",  "простой перегон", UI_GEN_DASH_DISTILLATION },
    { "rectify", "Ректификация", "колонна",        UI_GEN_DASH_RECTIFICATION },
    { "beer",    "Пивоварение",  "затор · варка",  UI_GEN_DASH_BEER },
    { "nbk",     "НБК",          "непрерывная",    UI_GEN_DASH_NBK },
    { "pvk",     "ПВК",          "рубашка",        UI_GEN_DASH_PVK },
    { "vacuum",  "Вакуум",       "перегонка",      UI_GEN_DASH_VACUUM },
    { "double",  "Двойная",      "фракции",        UI_GEN_DASH_DOUBLE },
    { "ferment", "Брожение",     "профиль",        UI_GEN_DASH_FERMENTATION },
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
    lv_obj_set_flex_grow(r, 1);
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

static void on_mode_start_long(lv_event_t *e);
static void on_mode_click(lv_event_t *e);

/* Плитка режима: заголовок и подпись по центру, вся плитка — одна цель. */
static lv_obj_t *make_mode_button(lv_obj_t *row, const mode_entry_t *m)
{
    lv_obj_t *b = ui_fut_panel(row);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, LV_PCT(100));
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 8, 0);
    lv_obj_set_style_pad_gap(b, 4, 0);
    lv_obj_add_event_cb(b, on_mode_click, LV_EVENT_CLICKED, (void *)m);
    lv_obj_add_event_cb(b, on_mode_start_long, LV_EVENT_LONG_PRESSED, (void *)m);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);

    /* Сетка 4x2: правила HMI — заголовок cyr_16, подпись cyr_12. */
    lv_obj_t *title = ui_fut_label(b, m->title, &cyr_16, c_white);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);

    lv_obj_t *sub = ui_fut_label(b, m->subtitle, &cyr_12, c_muted);
    lv_obj_set_width(sub, LV_PCT(100));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
    return b;
}

/* Короткая кнопка нижнего ряда: одна строка, height задаёт родитель. */
static lv_obj_t *make_small_button(lv_obj_t *row, const char *title,
                                   lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *b = ui_fut_panel(row);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, LV_PCT(100));
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 4, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *lbl = ui_fut_label(b, title, &cyr_14, c_white);
    lv_obj_set_width(lbl, LV_PCT(100));
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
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

    /* Восемь режимов: 4 колонки x 2 ряда, как на наброске HMI. */
    const size_t modes_count = sizeof(s_modes) / sizeof(s_modes[0]);
    for (size_t i = 0; i < modes_count; i += 4) {
        lv_obj_t *row = make_row(grid);
        for (size_t j = i; j < modes_count && j < i + 4; j++) {
            make_mode_button(row, &s_modes[j]);
        }
    }

    /* Подготовка / Диагностика / Система раньше были недостижимы: их
     * update-функции вызываются телеметрией, но в навигации их не было.
     * Ряд идёт под плитками, поэтому плитка режима ниже наброска (155 против
     * 165): контент 376 px, ряд переходов 46 px, два зазора по 10 px. */
    lv_obj_t *nav_row = make_row(grid);
    lv_obj_set_flex_grow(nav_row, 0);
    lv_obj_set_height(nav_row, 46);
    static const struct {
        const char *title;
        ui_gen_screen_t screen;
    } nav[] = {
        { "ПОДГОТОВКА",  UI_GEN_PREPARATION },
        { "ДИАГНОСТИКА", UI_GEN_DIAGNOSTICS },
        { "СИСТЕМА",     UI_GEN_SYSTEM },
    };
    for (size_t i = 0; i < sizeof(nav) / sizeof(nav[0]); i++) {
        make_small_button(nav_row, nav[i].title, on_nav_click,
                          (void *)(intptr_t)nav[i].screen);
    }

    lv_obj_t *back = make_small_button(nav_row, "← НАЗАД", on_back_click, NULL);
    lv_obj_set_style_border_color(back, c_cyan, 0);

    lv_scr_load(scr);
    return scr;
}
