#include "ui_futuristic.h"
#include "ui_fonts.h"
#include "ui_metrics.h"
#include "ui_gen_content.h"
#include "ui_nav.h"
#include "hmi_telemetry.h"
#include <math.h>
#include <stdio.h>
#include <time.h>

static lv_obj_t *s_clock;
static lv_obj_t *s_status_dot;
static lv_obj_t *s_status_lbl;
static lv_obj_t *s_alarm_lbl;
static uint32_t s_clock_epoch;
static ui_fut_overlay_cb_t s_overlay_cb;

static void overlay_event_cb(lv_event_t *e)
{
    if (s_overlay_cb) s_overlay_cb(lv_event_get_user_data(e));
}

void ui_fut_set_overlay_cb(ui_fut_overlay_cb_t cb)
{
    s_overlay_cb = cb;
}

static lv_color_t c_glass, c_glass2, c_line, c_cyan, c_blue;
static lv_color_t c_green, c_yellow, c_white, c_muted;

static void ensure_colors(void)
{
    c_glass  = lv_color_hex(UI_GLASS);
    c_glass2 = lv_color_hex(UI_GLASS_ALT);
    c_line   = lv_color_hex(UI_HMI_LINE);
    c_cyan   = lv_color_hex(UI_NEON_CYAN);
    c_blue   = lv_color_hex(UI_NEON_BLUE);
    c_green  = lv_color_hex(UI_BRIGHT_GREEN);
    c_yellow = lv_color_hex(UI_WARN_YELLOW);
    c_white  = lv_color_hex(UI_WHITE);
    c_muted  = lv_color_hex(UI_MUTED_BLUE);
}

/* Статус в верхней панели: связь, E-STOP, работа/пауза/останов. */
static void update_status(void)
{
    if (!s_status_dot || !s_status_lbl) return;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    const char *txt = "ОСТАНОВ";
    uint32_t color = UI_MUTED_BLUE;
    if (!tm || !tm->link) {
        txt = "НЕТ СВЯЗИ";
        color = UI_WARN_ORANGE;
    } else if (tm->estop_active) {
        txt = "E-STOP";
        color = UI_RED;
    } else if (tm->pause) {
        txt = "ПАУЗА";
        color = UI_AMBER;
    } else if (tm->run) {
        txt = "РАБОТА";
        color = UI_GREEN;
    }
    lv_label_set_text(s_status_lbl, txt);
    lv_obj_set_style_bg_color(s_status_dot, lv_color_hex(color), 0);

    if (s_alarm_lbl) {
        int n = 0;
        if (tm) {
            if (!tm->link) n++;
            if (tm->estop_active) n++;
            if (tm->flood_active) n++;
            if (tm->overflow_latched || tm->volume_overflow) n++;
            if (tm->eq_lock_active) n++;
            if (tm->volume_guard_active) n++;
            if (tm->volume_no_flow) n++;
        }
        if (n > 0) {
            lv_label_set_text_fmt(s_alarm_lbl, LV_SYMBOL_WARNING " %d", n);
            lv_obj_set_style_text_color(s_alarm_lbl, lv_color_hex(UI_RED), 0);
        } else {
            lv_label_set_text(s_alarm_lbl, LV_SYMBOL_WARNING);
            lv_obj_set_style_text_color(s_alarm_lbl, lv_color_hex(UI_MUTED_BLUE), 0);
        }
    }
}

static void alarm_click_cb(lv_event_t *e)
{
    (void)e;
    ui_nav_show((ui_target_t){ UI_TARGET_GEN,
                               (uint16_t)ui_state_alarms_screen() });
}

lv_obj_t *ui_fut_label(lv_obj_t *parent, const char *txt,
                       const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

lv_obj_t *ui_fut_dot(lv_obj_t *parent, lv_color_t color, int size)
{
    lv_obj_t *d = lv_obj_create(parent);
    lv_obj_set_size(d, size, size);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, color, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_set_style_pad_all(d, 0, 0);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    return d;
}

lv_obj_t *ui_fut_panel(lv_obj_t *parent)
{
    ensure_colors();
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_style_radius(p, UI_CARD_R, 0);
    lv_obj_set_style_bg_color(p, c_glass, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_pad_all(p, 10, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

lv_obj_t *ui_fut_panel_active(lv_obj_t *parent)
{
    lv_obj_t *p = ui_fut_panel(parent);
    lv_obj_set_style_bg_color(p, c_glass2, 0);
    lv_obj_set_style_border_color(p, c_cyan, 0);
    lv_obj_set_style_border_width(p, 2, 0);
    /* Активное состояние: синяя рамка + лёгкое свечение 0 0 10px #1E90FF */
    lv_obj_set_style_shadow_color(p, c_cyan, 0);
    lv_obj_set_style_shadow_width(p, 10, 0);
    lv_obj_set_style_shadow_spread(p, 1, 0);
    lv_obj_set_style_shadow_opa(p, LV_OPA_80, 0);
    return p;
}

lv_obj_t *ui_fut_stage_pill(lv_obj_t *parent, const char *text)
{
    ensure_colors();
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_height(p, 38);
    lv_obj_set_width(p, 168);
    lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(p, lv_color_hex(UI_HMI_PANEL_BORDER), 0);
    lv_obj_set_style_border_width(p, 2, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_set_style_pad_left(p, 18, 0);
    lv_obj_set_style_pad_right(p, 18, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = ui_fut_label(p, text, &cyr_18,
                               lv_color_hex(UI_ON_ACCENT_CONTAINER));
    lv_obj_center(l);
    return p;
}

lv_obj_t *ui_fut_header(lv_obj_t *parent, const char *title,
                        const char *stage)
{
    ensure_colors();
    lv_obj_t *h = ui_fut_panel(parent);
    lv_obj_set_width(h, LV_PCT(100));
    lv_obj_set_height(h, 72);
    lv_obj_set_flex_flow(h, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(h, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(h, 12, 0);

    lv_obj_t *left = lv_obj_create(h);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_status_dot = ui_fut_dot(left, c_green, 12);
    s_status_lbl = ui_fut_label(left, "ОСТАНОВ", &cyr_18, c_white);
    /* Заголовок ограничен по ширине: длинные названия («Безопасность /
     * E-STOP») больше не выдавливают правый блок за границу экрана. */
    lv_obj_t *title_lbl = ui_fut_label(h, title, &cyr_28, c_white);
    lv_obj_set_flex_grow(title_lbl, 1);
    lv_label_set_long_mode(title_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_left(title_lbl, 12, 0);
    lv_obj_set_style_pad_right(title_lbl, 12, 0);

    lv_obj_t *right = lv_obj_create(h);
    lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(right, 0, 0);
    lv_obj_set_style_pad_all(right, 0, 0);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(right, 16, 0);
    ui_fut_stage_pill(right, stage ? stage : "ЭТАП: ТЕЛО");
    s_clock = ui_fut_label(right, "--:--:--",
                           &cyr_18, c_white);
    ui_fut_clock_tick();

    /* Глобальные иконки: аварии, справка и калькуляторы — на каждом экране */
    s_alarm_lbl = ui_fut_label(right, LV_SYMBOL_WARNING,
                               &lv_font_montserrat_18, c_muted);
    lv_obj_add_flag(s_alarm_lbl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_alarm_lbl, alarm_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *help = ui_fut_label(right, "?", &cyr_18, c_cyan);
    lv_obj_add_flag(help, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(help, overlay_event_cb, LV_EVENT_CLICKED,
                        UI_FUT_OVERLAY_HELP);

    lv_obj_t *calc = ui_fut_label(right, "fx", &cyr_18, c_cyan);
    lv_obj_add_flag(calc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(calc, overlay_event_cb, LV_EVENT_CLICKED,
                        UI_FUT_OVERLAY_CALC);

    ui_fut_label(right, LV_SYMBOL_WIFI, &lv_font_montserrat_18, c_cyan);
    ui_fut_label(right, "°C", &cyr_18, c_cyan);

    return h;
}

lv_obj_t *ui_fut_menu_button(lv_obj_t *parent, const char *icon,
                             const char *title, const char *subtitle,
                             bool active, lv_event_cb_t cb, void *user_data)
{
    ensure_colors();
    lv_obj_t *b = active ? ui_fut_panel_active(parent) : ui_fut_panel(parent);
    lv_obj_set_height(b, 140);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 14, 0);
    lv_obj_set_style_pad_gap(b, 12, 0);
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }

    /* Крупная иконка без квадратной рамки */
    lv_obj_t *ic = ui_fut_label(b, icon, &lv_font_montserrat_32,
                                lv_color_hex(UI_HMI_TEXT_SECONDARY));
    lv_obj_set_width(ic, 64);
    lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *txt = lv_obj_create(b);
    lv_obj_set_flex_grow(txt, 1);
    lv_obj_set_height(txt, LV_PCT(100));
    lv_obj_set_style_bg_opa(txt, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(txt, 0, 0);
    lv_obj_set_style_pad_all(txt, 0, 0);
    lv_obj_set_style_pad_gap(txt, 10, 0);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(txt, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    ui_fut_label(txt, title, &cyr_24, c_white);
    ui_fut_label(txt, subtitle, &cyr_16, c_muted);

    ui_fut_label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_28, c_white);
    return b;
}

lv_obj_t *ui_fut_tile(lv_obj_t *parent, const char *icon, const char *title,
                      const char *subtitle, bool active,
                      lv_event_cb_t cb, void *user_data)
{
    ensure_colors();
    lv_obj_t *b = active ? ui_fut_panel_active(parent) : ui_fut_panel(parent);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 8, 0);
    lv_obj_set_style_pad_gap(b, 4, 0);
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_t *ic = ui_fut_label(b, icon, &lv_font_montserrat_32, c_cyan);

    lv_obj_t *t = ui_fut_label(b, title, &cyr_24, c_white);
    lv_obj_set_width(t, LV_PCT(100));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

    lv_obj_t *s = ui_fut_label(b, subtitle, &cyr_14, c_muted);
    lv_obj_set_width(s, LV_PCT(100));
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);

    (void)ic;
    return b;
}

void ui_fut_clock_set_epoch(uint32_t epoch)
{
    s_clock_epoch = epoch;
    ui_fut_clock_tick();
}

void ui_fut_clock_tick(void)
{
    update_status();
    if (!s_clock) return;

    time_t now = s_clock_epoch ? (time_t)s_clock_epoch : time(NULL);
    struct tm tmv;
    if (localtime_r(&now, &tmv) == NULL) {
        lv_label_set_text(s_clock, "--:--:--");
        return;
    }
    lv_label_set_text_fmt(s_clock, "%02d:%02d:%02d",
                          tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
}

/* ===== Numeric edit popup (last-digit step) ===== */

typedef struct {
    lv_obj_t *overlay;
    lv_obj_t *value_lbl;
    float value;
    float min;
    float max;
    float step;
    int decimals;
    char suffix[16];
    ui_fut_value_apply_cb_t on_apply;
    void *user_data;
} edit_popup_t;

static edit_popup_t s_edit;

static void edit_fmt_value(char *buf, size_t n, float v, int decimals, const char *suffix)
{
    char num[32];
    snprintf(num, sizeof(num), "%.*f", decimals, (double)v);
    if (suffix && suffix[0]) snprintf(buf, n, "%s%s", num, suffix);
    else snprintf(buf, n, "%s", num);
}

static void edit_update_label(void)
{
    if (!s_edit.value_lbl) return;
    char buf[48];
    edit_fmt_value(buf, sizeof(buf), s_edit.value, s_edit.decimals, s_edit.suffix);
    lv_label_set_text(s_edit.value_lbl, buf);
}

static void edit_close(void)
{
    if (s_edit.overlay) {
        lv_obj_del(s_edit.overlay);
        s_edit.overlay = NULL;
        s_edit.value_lbl = NULL;
    }
}

static void edit_cancel_cb(lv_event_t *e)
{
    (void)e;
    edit_close();
}

static void edit_noop_cb(lv_event_t *e)
{
    (void)e;
}

static void edit_apply_cb(lv_event_t *e)
{
    (void)e;
    ui_fut_value_apply_cb_t cb = s_edit.on_apply;
    void *ud = s_edit.user_data;
    float v = s_edit.value;
    edit_close();
    if (cb) cb(v, ud);
}

static void edit_delta_cb(lv_event_t *e)
{
    intptr_t dir = (intptr_t)lv_event_get_user_data(e);
    float v = s_edit.value + (float)dir * s_edit.step;
    if (v < s_edit.min) v = s_edit.min;
    if (v > s_edit.max) v = s_edit.max;
    /* avoid float drift */
    float p = powf(10.f, (float)s_edit.decimals);
    v = roundf(v * p) / p;
    s_edit.value = v;
    edit_update_label();
}

void ui_fut_edit_value(const char *title, float value, float min, float max,
                       int decimals, const char *suffix,
                       ui_fut_value_apply_cb_t on_apply, void *user_data)
{
    ensure_colors();
    edit_close();

    if (decimals < 0) decimals = 0;
    if (decimals > 6) decimals = 6;
    float step = 1.f;
    for (int i = 0; i < decimals; i++) step /= 10.f;
    if (max < min) { float t = min; min = max; max = t; }
    if (value < min) value = min;
    if (value > max) value = max;
    float p = powf(10.f, (float)decimals);
    value = roundf(value * p) / p;

    s_edit.value = value;
    s_edit.min = min;
    s_edit.max = max;
    s_edit.step = step;
    s_edit.decimals = decimals;
    s_edit.on_apply = on_apply;
    s_edit.user_data = user_data;
    snprintf(s_edit.suffix, sizeof(s_edit.suffix), "%s", suffix ? suffix : "");

    lv_obj_t *layer = lv_layer_top();
    s_edit.overlay = lv_obj_create(layer);
    lv_obj_set_size(s_edit.overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_edit.overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_edit.overlay, LV_OPA_60, 0);
    lv_obj_set_style_border_width(s_edit.overlay, 0, 0);
    lv_obj_set_style_radius(s_edit.overlay, 0, 0);
    lv_obj_clear_flag(s_edit.overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_edit.overlay, edit_cancel_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *panel = ui_fut_panel_active(s_edit.overlay);
    lv_obj_set_size(panel, 360, 220);
    lv_obj_center(panel);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    /* stop click propagation to overlay */
    lv_obj_add_event_cb(panel, edit_noop_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *t = ui_fut_label(panel, title ? title : "ЗНАЧЕНИЕ", &cyr_20, c_white);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 4);

    char vbuf[48];
    edit_fmt_value(vbuf, sizeof(vbuf), s_edit.value, s_edit.decimals, s_edit.suffix);
    s_edit.value_lbl = ui_fut_label(panel, vbuf, &cyr_32, c_cyan);
    lv_obj_align(s_edit.value_lbl, LV_ALIGN_CENTER, 0, -18);

    char stepbuf[32];
    snprintf(stepbuf, sizeof(stepbuf), "ШАГ %.*f", decimals, (double)step);
    lv_obj_t *sl = ui_fut_label(panel, stepbuf, &cyr_14, c_muted);
    lv_obj_align(sl, LV_ALIGN_CENTER, 0, 18);

    lv_obj_t *btn_minus = lv_btn_create(panel);
    lv_obj_set_size(btn_minus, 72, 52);
    lv_obj_align(btn_minus, LV_ALIGN_LEFT_MID, 8, -18);
    lv_obj_set_style_bg_color(btn_minus, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(btn_minus, c_cyan, 0);
    lv_obj_set_style_border_width(btn_minus, 1, 0);
    lv_obj_add_event_cb(btn_minus, edit_delta_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *lm = lv_label_create(btn_minus);
    lv_label_set_text(lm, LV_SYMBOL_MINUS);
    lv_obj_center(lm);

    lv_obj_t *btn_plus = lv_btn_create(panel);
    lv_obj_set_size(btn_plus, 72, 52);
    lv_obj_align(btn_plus, LV_ALIGN_RIGHT_MID, -8, -18);
    lv_obj_set_style_bg_color(btn_plus, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(btn_plus, c_cyan, 0);
    lv_obj_set_style_border_width(btn_plus, 1, 0);
    lv_obj_add_event_cb(btn_plus, edit_delta_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *lp = lv_label_create(btn_plus);
    lv_label_set_text(lp, LV_SYMBOL_PLUS);
    lv_obj_center(lp);

    lv_obj_t *btn_ok = lv_btn_create(panel);
    lv_obj_set_size(btn_ok, 120, 40);
    lv_obj_align(btn_ok, LV_ALIGN_BOTTOM_RIGHT, -10, -8);
    lv_obj_set_style_bg_color(btn_ok, lv_color_hex(UI_HMI_SUCCESS_DARK), 0);
    lv_obj_set_style_border_color(btn_ok, c_green, 0);
    lv_obj_set_style_border_width(btn_ok, 1, 0);
    lv_obj_add_event_cb(btn_ok, edit_apply_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lok = ui_fut_label(btn_ok, "OK", &cyr_18, c_white);
    lv_obj_center(lok);

    lv_obj_t *btn_cancel = lv_btn_create(panel);
    lv_obj_set_size(btn_cancel, 120, 40);
    lv_obj_align(btn_cancel, LV_ALIGN_BOTTOM_LEFT, 10, -8);
    lv_obj_set_style_bg_color(btn_cancel, lv_color_hex(UI_DANGER_SOFT), 0);
    lv_obj_set_style_border_color(btn_cancel, lv_color_hex(UI_HMI_DANGER_BRIGHT), 0);
    lv_obj_set_style_border_width(btn_cancel, 1, 0);
    lv_obj_add_event_cb(btn_cancel, edit_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lc = ui_fut_label(btn_cancel, "ОТМЕНА", &cyr_16, c_white);
    lv_obj_center(lc);
}

/* --- Экранная клавиатура для текстовых полей --- */
static void kb_focus_cb(lv_event_t *e)
{
    lv_obj_t *kb = (lv_obj_t *)lv_event_get_user_data(e);
    lv_obj_t *ta = lv_event_get_target(e);
    if (!kb) return;
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_clear_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(kb);
}

static void kb_blur_cb(lv_event_t *e)
{
    lv_obj_t *kb = (lv_obj_t *)lv_event_get_user_data(e);
    if (kb) lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *ui_fut_keyboard(lv_obj_t *scr, lv_keyboard_mode_t mode)
{
    lv_obj_t *kb = lv_keyboard_create(scr);
    lv_obj_set_size(kb, LV_PCT(100), 150);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(kb, &cyr_16, 0);
    lv_keyboard_set_mode(kb, mode);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(kb, kb_blur_cb, LV_EVENT_READY, kb);
    lv_obj_add_event_cb(kb, kb_blur_cb, LV_EVENT_CANCEL, kb);
    return kb;
}

void ui_fut_keyboard_bind(lv_obj_t *kb, lv_obj_t *ta)
{
    if (!kb || !ta) return;
    lv_obj_add_event_cb(ta, kb_focus_cb, LV_EVENT_FOCUSED, kb);
    lv_obj_add_event_cb(ta, kb_blur_cb, LV_EVENT_DEFOCUSED, kb);
}
