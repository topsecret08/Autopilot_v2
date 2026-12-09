#include "ui.h"
#include "ui_builder.h"
#include "ui_theme.h"
#include "modes/beer_recipe.h"
#include <stdio.h>
#include <string.h>

extern lv_obj_t* ui_make_page(const char *title);
extern void ui_toast(const char *msg);
extern void cb_beer_edit_recipe(void*);
extern void cb_beer_add_step(void*);
extern void cb_beer_save(void*);
extern void cb_beer_start_recipe(void*);
extern void cb_beer_del_step(void*);
extern int  beer_editor_recipe_idx(void);
extern void beer_editor_select_step(int step);
extern int  beer_editor_step_idx(void);

static void cb_new_beer_recipe(lv_event_t *e) {
    (void)e;
    beer_recipe_new();
    ui_beer_editor_list();
}

static void cb_edit_beer_step(lv_event_t *e) {
    int step = (int)(intptr_t)lv_event_get_user_data(e);
    beer_editor_select_step(step);
    ui_beer_editor_step_edit();
}

void ui_beer_editor_list(void) {
    lv_obj_t *c = ui_make_page("Мои рецепты пива");
    beer_recipe_t *recipes;
    int n = beer_recipe_list(&recipes);

    static ui_list_item_t items[20];
    static char subs[20][64];

    for (int i = 0; i < n; i++) {
        snprintf(subs[i], sizeof(subs[i]), "%.0f л · %d этапов",
                 recipes[i].batch_size_l, recipes[i].step_count);
        items[i] = (ui_list_item_t){
            .icon = "🍺",
            .title = recipes[i].name,
            .subtitle = subs[i],
            .on_click = cb_beer_edit_recipe,
            .ctx = (void*)(intptr_t)i
        };
    }
    ui_build_list(c, items, n);

    // Кнопка "Создать"
    lv_obj_t *btn = lv_btn_create(c);
    lv_obj_set_size(btn, 160, 50);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_RIGHT, -20, -20);
    ui_style_apply_btn_primary(btn);
    lv_obj_t *l = lv_label_create(btn);
    lv_label_set_text(l, "＋ Создать");
    lv_obj_center(l);
    lv_obj_add_event_cb(btn, cb_new_beer_recipe, LV_EVENT_CLICKED, NULL);
}

void ui_beer_editor_steps(int recipe_idx) {
    beer_recipe_t *r = beer_recipe_get(recipe_idx);
    if (!r) return;

    lv_obj_t *c = ui_make_page(r->name);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(c, 4, 0);

    for (int i = 0; i < r->step_count; i++) {
        beer_step_t *st = &r->steps[i];
        lv_obj_t *row = lv_btn_create(c);
        lv_obj_set_size(row, LV_PCT(100), 56);
        ui_style_apply_card(row);
        lv_obj_set_style_shadow_width(row, 0, 0);

        lv_obj_t *lbl = lv_label_create(row);
        char buf[96];
        snprintf(buf, sizeof(buf), "%d. %s\n%.0f°C · %u мин",
                 i + 1, st->name, st->temp, (unsigned)(st->duration_sec / 60));
        lv_label_set_text(lbl, buf);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_add_event_cb(row, cb_edit_beer_step, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }

    static ui_button_t btns[] = {
        {"＋ Этап", "➕", 0x34C759, NULL, NULL},
        {"Сохранить", "💾", 0x007AFF, NULL, NULL},
        {"Запустить", "▶", 0xFF9500, NULL, NULL},
    };
    btns[0].on_click = cb_beer_add_step;
    btns[1].on_click = cb_beer_save;
    btns[2].on_click = cb_beer_start_recipe;
    ui_build_button_bar(c, btns, 3);
}

/* Редактор этапа: поле выбирается нажатием на строку, кнопки «−»/«+»
 * меняют значение выбранного поля. Сохранение идёт сразу в файл рецепта. */
static int s_field = 0; /* 0 — температура, 1 — длительность */

static void step_page(void);

static void cb_step_select(void *ctx) {
    s_field = (int)(intptr_t)ctx;
    step_page();
}

static void cb_step_adjust(void *ctx) {
    beer_recipe_t *r = beer_recipe_get(beer_editor_recipe_idx());
    int step = beer_editor_step_idx();
    if (!r || step < 0 || step >= r->step_count) return;
    beer_step_t *st = &r->steps[step];
    int delta = (int)(intptr_t)ctx;

    if (s_field == 0) {
        st->temp += (float)delta;
        if (st->temp < 0.0f) st->temp = 0.0f;
        if (st->temp > 120.0f) st->temp = 120.0f;
    } else {
        int32_t sec = (int32_t)st->duration_sec + delta * 300;
        if (sec < 0) sec = 0;
        if (sec > 86400) sec = 86400;
        st->duration_sec = (uint32_t)sec;
    }
    beer_recipe_save(r);
    step_page();
}

static void cb_step_save(void *ctx) {
    (void)ctx;
    beer_recipe_t *r = beer_recipe_get(beer_editor_recipe_idx());
    if (r) beer_recipe_save(r);
    ui_toast("Этап сохранён");
}

static void cb_step_done(void *ctx) {
    (void)ctx;
    ui_beer_editor_steps(beer_editor_recipe_idx());
}

static void cb_step_del(void *ctx) {
    (void)ctx;
    cb_beer_del_step(NULL);
}

static void step_page(void) {
    beer_recipe_t *r = beer_recipe_get(beer_editor_recipe_idx());
    int step = beer_editor_step_idx();
    if (!r || step < 0 || step >= r->step_count) return;
    beer_step_t *st = &r->steps[step];

    char title[64];
    snprintf(title, sizeof(title), "Этап %d из %d", step + 1, r->step_count);
    lv_obj_t *c = ui_make_page(title);

    lv_obj_t *l = lv_label_create(c);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_label_set_text(l, st->name);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);

    char sub_t[48];
    char sub_d[48];
    snprintf(sub_t, sizeof(sub_t), "%.0f °C%s", st->temp, s_field == 0 ? "  ‹" : "");
    snprintf(sub_d, sizeof(sub_d), "%u мин%s",
             (unsigned)(st->duration_sec / 60), s_field == 1 ? "  ‹" : "");

    static ui_list_item_t items[3];
    items[0] = (ui_list_item_t){
        .icon = "🌡", .title = "Температура", .subtitle = sub_t,
        .on_click = cb_step_select, .ctx = (void*)(intptr_t)0,
    };
    items[1] = (ui_list_item_t){
        .icon = "⏱", .title = "Длительность", .subtitle = sub_d,
        .on_click = cb_step_select, .ctx = (void*)(intptr_t)1,
    };
    items[2] = (ui_list_item_t){
        .icon = "🗑", .title = "Удалить этап", .is_destructive = 1,
        .on_click = cb_step_del,
    };
    ui_build_list(c, items, 3);

    static ui_button_t btns[] = {
        {"−", "−", 0x007AFF, NULL, NULL},
        {"+", "+", 0x007AFF, NULL, NULL},
        {"Сохранить", "💾", 0x2ECC71, NULL, NULL},
        {"Готово", "›", 0x007AFF, NULL, NULL},
    };
    btns[0].on_click = cb_step_adjust;
    btns[0].ctx = (void*)(intptr_t)-1;
    btns[1].on_click = cb_step_adjust;
    btns[1].ctx = (void*)(intptr_t)1;
    btns[2].on_click = cb_step_save;
    btns[2].ctx = NULL;
    btns[3].on_click = cb_step_done;
    btns[3].ctx = NULL;
    ui_build_button_bar(c, btns, 4);
}

void ui_beer_editor_step_edit(void) {
    step_page();
}