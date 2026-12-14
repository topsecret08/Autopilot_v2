/*
 * Жесты и быстрые панели HMI (Android-подобная навигация).
 *
 * Работает на штатном механизме LVGL 8:
 *   - нажатие на экран запоминает точку старта (для «кромочных» жестов);
 *   - LV_EVENT_GESTURE приходит на экран, потому что всем потомкам
 *     выставлен LV_OBJ_FLAG_GESTURE_BUBBLE;
 *   - после жеста вызывается lv_indev_wait_release(), иначе LVGL на
 *     отпускании пришлёт CLICKED и свайп «нажмёт» плитку под пальцем.
 */

#include "ui_gestures.h"

#include "ui_fonts.h"
#include "ui_futuristic.h"
#include "ui_custom_layout.h"
#include "ui_generated.h"
#include "ui_gen_content.h"
#include "ui_layout.h"
#include "ui_metrics.h"
#include "ui_nav.h"

#define G_W          800
#define G_H          480
#define G_SHADE_H    300
#define G_QUICK_H    170

#define G_EDGE_TOP   80    /* свайп вниз должен начаться у верхней кромки */
#define G_EDGE_BOT   400   /* свайп вверх — у нижней кромки */
#define G_EDGE_X     80    /* назад/вперёд — свайп от боковой кромки */
#define G_SCROLL_EPS 2     /* остаток прокрутки, который считаем нулём */

/* Действие кнопки: (kind << 12) | index. */
#define ACT_TARGET  1
#define ACT_BACK    2
#define ACT_FORWARD 3
#define ACT_SHADE   4
#define ACT_CUSTOM  5
#define ACT_SHIFT   12

static lv_obj_t *s_attached;
static lv_obj_t *s_backdrop;
static lv_obj_t *s_shade;
static lv_obj_t *s_quick;

static lv_point_t s_start;
static bool s_start_ok;
/* Нажатие началось внутри прокручиваемого списка. */
static bool s_start_scroll;

static ui_target_t s_targets[16];
static int s_targets_n;

static void close_overlays(void);
static void shade_open(void);

/* ------------------------------------------------------------------ utils */

static void anim_y_cb(void *obj, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)obj, (lv_coord_t)v);
}

static void slide_to(lv_obj_t *obj, int32_t from, int32_t to)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, anim_y_cb);
    lv_anim_start(&a);
}

static lv_color_t col_cyan(void)  { return lv_color_hex(UI_NEON_CYAN); }
static lv_color_t col_white(void) { return lv_color_hex(UI_WHITE); }
static lv_color_t col_muted(void) { return lv_color_hex(UI_MUTED_BLUE); }

/* --------------------------------------------------------------- bubbling */

static void enable_descendants(lv_obj_t *obj)
{
    uint32_t n = lv_obj_get_child_cnt(obj);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *ch = lv_obj_get_child(obj, i);
        lv_obj_add_flag(ch, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_flag(ch, LV_OBJ_FLAG_GESTURE_BUBBLE);
        enable_descendants(ch);
    }
}

void ui_gestures_enable_bubbling(lv_obj_t *root)
{
    if (!root) return;
    /* У корня флага GESTURE_BUBBLE быть не должно: LVGL ищет получателя
     * жеста, поднимаясь вверх, пока флаг стоит, и без флага отдаёт событие
     * этому объекту. Если пометить и корень, поиск уйдёт в NULL. */
    lv_obj_add_flag(root, LV_OBJ_FLAG_EVENT_BUBBLE);
    enable_descendants(root);
}

/* ---------------------------------------------------------------- actions */

static void action_cb(lv_event_t *e)
{
    intptr_t v = (intptr_t)lv_event_get_user_data(e);
    int kind = (int)(v >> ACT_SHIFT);
    int idx = (int)(v & 0xFFF);

    switch (kind) {
    case ACT_TARGET:
        if (idx >= 0 && idx < s_targets_n) {
            ui_target_t t = s_targets[idx];
            close_overlays();
            ui_nav_show(t);
        }
        break;
    case ACT_BACK:
        close_overlays();
        ui_nav_back();
        break;
    case ACT_FORWARD:
        close_overlays();
        ui_nav_forward();
        break;
    case ACT_SHADE:
        close_overlays();
        shade_open();
        break;
    case ACT_CUSTOM: {
        close_overlays();
        int m = ui_custom_layout_start_mode();
        if (m >= 0) {
            ui_nav_show((ui_target_t){ UI_TARGET_CUSTOM, (uint16_t)m });
        } else {
            int st = ui_gen_find("settings");
            ui_nav_show((ui_target_t){ UI_TARGET_GEN,
                (uint16_t)(st >= 0 ? st : UI_GEN_MAIN) });
        }
        break;
    }
    default:
        break;
    }
}

static lv_obj_t *make_action_btn(lv_obj_t *parent, const char *sym,
                                 const char *caption, int kind, int idx)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, LV_PCT(100));
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(UI_GLASS), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_pad_all(b, 6, 0);
    lv_obj_set_style_pad_gap(b, 2, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(b, action_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)(((intptr_t)kind << ACT_SHIFT) | idx));

    ui_fut_label(b, sym, &lv_font_montserrat_24, col_cyan());
    lv_obj_t *cap = ui_fut_label(b, caption, &cyr_14, col_white());
    lv_obj_set_width(cap, LV_PCT(100));
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);
    return b;
}

/* --------------------------------------------------------------- overlays */

static void backdrop_cb(lv_event_t *e)
{
    (void)e;
    close_overlays();
}

static lv_obj_t *make_backdrop(void)
{
    lv_obj_t *b = lv_obj_create(lv_layer_top());
    lv_obj_set_size(b, G_W, G_H);
    lv_obj_set_pos(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_50, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_radius(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, backdrop_cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static lv_obj_t *make_sheet(int height, int y_from)
{
    lv_obj_t *p = lv_obj_create(lv_layer_top());
    lv_obj_set_size(p, G_W, height);
    lv_obj_set_pos(p, 0, y_from);
    lv_obj_set_style_bg_color(p, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(UI_HMI_PANEL_BORDER), 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_radius(p, 0, 0);
    lv_obj_set_style_pad_all(p, 12, 0);
    lv_obj_set_style_pad_gap(p, 8, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

static lv_obj_t *make_sheet_header(lv_obj_t *sheet, const char *title)
{
    lv_obj_t *row = lv_obj_create(sheet);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 34);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    ui_fut_label(row, title, &cyr_20, col_white());

    lv_obj_t *close = lv_label_create(row);
    lv_label_set_text(close, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_font(close, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(close, col_muted(), 0);
    lv_obj_add_flag(close, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(close, backdrop_cb, LV_EVENT_CLICKED, NULL);
    return row;
}

static lv_obj_t *make_button_row(lv_obj_t *sheet, int height)
{
    lv_obj_t *row = lv_obj_create(sheet);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_height(row, height);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

void ui_gestures_close(void)
{
    close_overlays();
}

static void close_overlays(void)
{
    if (s_shade) {
        lv_obj_t *o = s_shade;
        s_shade = NULL;
        lv_obj_del(o);
    }
    if (s_quick) {
        lv_obj_t *o = s_quick;
        s_quick = NULL;
        lv_obj_del(o);
    }
    if (s_backdrop) {
        lv_obj_t *o = s_backdrop;
        s_backdrop = NULL;
        lv_obj_del(o);
    }
}

/* «Шторка» сверху: иконки быстрого доступа (8 разделов). */
static void shade_open(void)
{
    close_overlays();
    s_targets_n = 0;

    s_backdrop = make_backdrop();
    s_shade = make_sheet(G_SHADE_H, -G_SHADE_H);
    make_sheet_header(s_shade, "БЫСТРЫЙ ДОСТУП");

    int dash = (int)ui_state_start_screen();
    int alarms = ui_gen_find("alarms");
    int journal = ui_gen_find("journal");
    int equipment = ui_gen_find("equipment");
    struct {
        const char *sym;
        const char *cap;
        uint8_t kind;
        uint16_t id;
    } items[6] = {
        {LV_SYMBOL_PLAY,     "Дашборд",     UI_TARGET_GEN, (uint16_t)dash},
        {LV_SYMBOL_WARNING,  "Аварии",      UI_TARGET_GEN,
            (uint16_t)(alarms >= 0 ? alarms : UI_GEN_MAIN)},
        {LV_SYMBOL_FILE,     "Журнал",      UI_TARGET_GEN,
            (uint16_t)(journal >= 0 ? journal : UI_GEN_MAIN)},
        {LV_SYMBOL_SETTINGS, "Оборудование", UI_TARGET_GEN,
            (uint16_t)(equipment >= 0 ? equipment : UI_GEN_MAIN)},
        {LV_SYMBOL_DRIVE,    "Система",     UI_TARGET_GEN, UI_GEN_SYSTEM},
        {LV_SYMBOL_IMAGE,    "Моя схема",   ACT_CUSTOM, 0},
    };
    const int n = (int)(sizeof(items) / sizeof(items[0]));
    const int per_row = 5;

    for (int r = 0; r * per_row < n; r++) {
        lv_obj_t *row = make_button_row(s_shade, 100);
        for (int c = 0; c < per_row; c++) {
            int i = r * per_row + c;
            if (i >= n) {
                /* Пустой слот, чтобы последний ряд не растягивал кнопки. */
                lv_obj_t *sp = lv_obj_create(row);
                lv_obj_set_flex_grow(sp, 1);
                lv_obj_set_height(sp, LV_PCT(100));
                lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(sp, 0, 0);
                continue;
            }
            if (items[i].kind == ACT_CUSTOM) {
                make_action_btn(row, items[i].sym, items[i].cap, ACT_CUSTOM, 0);
                continue;
            }
            s_targets[s_targets_n] = (ui_target_t){ items[i].kind, items[i].id };
            make_action_btn(row, items[i].sym, items[i].cap,
                            ACT_TARGET, s_targets_n);
            s_targets_n++;
        }
    }

    slide_to(s_shade, -G_SHADE_H, 0);
}

/* Панель быстрых переходов снизу. */
static void quick_open(void)
{
    close_overlays();
    s_targets_n = 0;

    s_backdrop = make_backdrop();
    s_quick = make_sheet(G_QUICK_H, G_H);

    make_sheet_header(s_quick, "ПЕРЕХОДЫ");

    lv_obj_t *row = make_button_row(s_quick, 90);
    make_action_btn(row, LV_SYMBOL_LEFT, "Назад", ACT_BACK, 0);
    make_action_btn(row, LV_SYMBOL_RIGHT, "Вперёд", ACT_FORWARD, 0);

    s_targets[s_targets_n] = (ui_target_t){ UI_TARGET_GEN, UI_GEN_MAIN };
    make_action_btn(row, LV_SYMBOL_HOME, "Меню", ACT_TARGET, s_targets_n++);

    s_targets[s_targets_n] = (ui_target_t){ UI_TARGET_GEN, UI_GEN_HELP };
    make_action_btn(row, LV_SYMBOL_FILE, "Справка", ACT_TARGET, s_targets_n++);

    s_targets[s_targets_n] = (ui_target_t){ UI_TARGET_GEN, UI_GEN_CALCULATORS };
    make_action_btn(row, "fx", "Расчёт", ACT_TARGET, s_targets_n++);

    make_action_btn(row, LV_SYMBOL_UP, "Шторка", ACT_SHADE, 0);

    slide_to(s_quick, G_H, G_H - G_QUICK_H);
}

/* ---------------------------------------------------------------- gestures */

/* Может ли прокручиваемый контейнер ещё ехать хотя бы в одну сторону.
 * Если контент целиком влез, свайп по нему ничего не прокручивает и
 * навигацию забирать незачем. */
static bool scroller_can_move(lv_obj_t *o)
{
    if (!lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE)) return false;
    if (!(lv_obj_get_scroll_dir(o) & (LV_DIR_VER | LV_DIR_HOR))) return false;
    return lv_obj_get_scroll_top(o) > G_SCROLL_EPS ||
           lv_obj_get_scroll_bottom(o) > G_SCROLL_EPS ||
           lv_obj_get_scroll_left(o) > G_SCROLL_EPS ||
           lv_obj_get_scroll_right(o) > G_SCROLL_EPS;
}

static bool started_in_scroller(lv_obj_t *o)
{
    while (o) {
        if (scroller_can_move(o)) return true;
        o = lv_obj_get_parent(o);
    }
    return false;
}

static bool is_interactive(lv_obj_t *o)
{
    while (o) {
        if (lv_obj_check_type(o, &lv_slider_class) ||
            lv_obj_check_type(o, &lv_btn_class) ||
            lv_obj_check_type(o, &lv_btnmatrix_class) ||
            lv_obj_check_type(o, &lv_chart_class) ||
            lv_obj_check_type(o, &lv_textarea_class) ||
            lv_obj_check_type(o, &lv_switch_class) ||
            lv_obj_check_type(o, &lv_roller_class))
            return true;
        o = lv_obj_get_parent(o);
    }
    return false;
}

static void on_screen_pressed(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_get_act();
    if (!indev) return;
    lv_indev_get_point(indev, &s_start);
    s_start_ok = true;
    /* Запоминаем на нажатии: список может уехать под пальцем, и на
     * отпускании его уже не найти. */
    s_start_scroll = started_in_scroller(lv_indev_get_obj_act());
}

/* Нажатие потеряно (палец ушёл, начался скролл, объект удалён): точка
 * старта больше не годна, иначе следующий свайп сработает без нажатия. */
static void on_screen_press_lost(lv_event_t *e)
{
    (void)e;
    s_start_ok = false;
    s_start_scroll = false;
}

static bool s_horizontal = true, s_shade_enabled = true, s_quick_enabled = true;

void ui_gestures_configure(bool horizontal, bool shade, bool quick)
{
    s_horizontal = horizontal;
    s_shade_enabled = shade;
    s_quick_enabled = quick;
}

static void on_screen_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_get_act();
    if (!indev) return;

    lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if ((!s_horizontal && (dir == LV_DIR_RIGHT || dir == LV_DIR_LEFT)) ||
        (!s_shade_enabled && dir == LV_DIR_BOTTOM) ||
        (!s_quick_enabled && dir == LV_DIR_TOP) ||
        (lv_indev_get_obj_act() && lv_obj_check_type(lv_indev_get_obj_act(), &lv_slider_class))) {
        s_start_ok = false;
        return;
    }

    /* Свайп не должен превращаться в CLICKED на отпускании. */
    lv_indev_wait_release(indev);

    /* Свайп, начатый на слайдере/кнопке/графике, — это управление виджетом,
     * а не навигация. */
    lv_obj_t *obj_act = lv_indev_get_obj_act();
    bool on_widget = is_interactive(obj_act);

    switch (dir) {
    case LV_DIR_RIGHT:
        /* «Назад»: от левой кромки или с любого места вне виджетов.
         * Внутри списка свайп не забираем: кромка главнее (как в Android). */
        if (s_start_ok && s_start.x <= G_EDGE_X)
            ui_nav_back();
        else if (!on_widget && !s_start_scroll && !ui_state_settings_swipe(-1))
            ui_nav_back();
        break;
    case LV_DIR_LEFT:
        /* «Вперёд»: от правой кромки или с любого места вне виджетов. */
        if (s_start_ok && s_start.x >= G_W - G_EDGE_X)
            ui_nav_forward();
        else if (!on_widget && !s_start_scroll && !ui_state_settings_swipe(1))
            ui_nav_forward();
        break;
    case LV_DIR_BOTTOM:
        if (s_start_ok && s_start.y <= G_EDGE_TOP) shade_open();
        break;
    case LV_DIR_TOP:
        if (s_start_ok && s_start.y >= G_EDGE_BOT) quick_open();
        break;
    default:
        break;
    }
    s_start_ok = false;
    s_start_scroll = false;
}

static void on_screen_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) == s_attached) s_attached = NULL;
}

void ui_gestures_attach(lv_obj_t *scr)
{
    if (!scr || scr == s_attached) return;
    s_attached = scr;
    ui_gestures_enable_bubbling(scr);
    s_start_ok = false;
    s_start_scroll = false;
    lv_obj_add_event_cb(scr, on_screen_pressed, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(scr, on_screen_press_lost, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(scr, on_screen_gesture, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(scr, on_screen_deleted, LV_EVENT_DELETE, NULL);
}

static void poll_cb(lv_timer_t *timer)
{
    (void)timer;
    ui_gestures_attach(lv_scr_act());
}

void ui_gestures_init(void)
{
    /* Экран могут создать в обход ui_nav (ручные экраны, overlay), поэтому
     * раз в 250 мс проверяем активный экран и доцепляем обработчики. */
    lv_timer_create(poll_cb, 250, NULL);
}
