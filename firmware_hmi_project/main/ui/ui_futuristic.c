#include "ui_futuristic.h"
#include "ui_fonts.h"
#include "ui_metrics.h"
#include "ui_gen_content.h"
#include "ui_generated.h"
#include "ui_nav.h"
#include "hmi_telemetry.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    if (strcmp(lv_label_get_text(s_status_lbl), txt) != 0)
        lv_label_set_text(s_status_lbl, txt);
    lv_color_t dot = lv_color_hex(color);
    if (lv_color_to32(lv_obj_get_style_bg_color(s_status_dot, 0)) !=
        lv_color_to32(dot))
        lv_obj_set_style_bg_color(s_status_dot, dot, 0);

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
        char buf[24];
        if (n > 0)
            snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING " %d", n);
        else
            snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING);
        if (strcmp(lv_label_get_text(s_alarm_lbl), buf) != 0)
            lv_label_set_text(s_alarm_lbl, buf);
        if (lv_color_to32(lv_obj_get_style_text_color(s_alarm_lbl, 0)) !=
            lv_color_to32(lv_color_hex(n > 0 ? UI_RED : UI_MUTED_BLUE)))
            lv_obj_set_style_text_color(s_alarm_lbl,
                                        lv_color_hex(n > 0 ? UI_RED : UI_MUTED_BLUE), 0);
    }
}

static void alarm_click_cb(lv_event_t *e)
{
    (void)e;
    ui_nav_show((ui_target_t){ UI_TARGET_GEN,
                               (uint16_t)ui_state_alarms_screen() });
}

static void wifi_click_cb(lv_event_t *e)
{
    (void)e;
    ui_nav_show((ui_target_t){ UI_TARGET_GEN, UI_GEN_NETWORK });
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

/* Отклик нажатия: пока палец на плитке, фон светлеет и появляется циановая
 * подсветка. LVGL снимает LV_STATE_PRESSED сам, в том числе когда нажатие
 * потеряно (палец ушёл в свайп), поэтому подсветка не залипает. */
static void press_feedback(lv_obj_t *o)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(DT_COLOR_SURFACE_HOVER),
                              LV_STATE_PRESSED);
    lv_obj_set_style_border_color(o, c_cyan, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_color(o, c_cyan, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(o, 10, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_opa(o, LV_OPA_50, LV_STATE_PRESSED);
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
    /* «Стекло» из макета: вертикальный градиент и светлая обводка.
     * Настоящий blur LVGL не умеет — имитируем цветом. */
    lv_obj_set_style_radius(p, 14, 0);
    lv_obj_set_style_bg_color(p, c_glass, 0);
    lv_obj_set_style_bg_grad_color(p, c_glass2, 0);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(UI_HMI_PANEL_BORDER), 0);
    lv_obj_set_style_pad_all(p, 10, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

lv_obj_t *ui_fut_panel_active(lv_obj_t *parent)
{
    lv_obj_t *p = ui_fut_panel(parent);
    lv_obj_set_style_border_color(p, c_cyan, 0);
    lv_obj_set_style_border_width(p, 2, 0);
    /* Активное состояние из макета: циановая рамка + свечение. */
    lv_obj_set_style_shadow_color(p, c_cyan, 0);
    lv_obj_set_style_shadow_width(p, 16, 0);
    lv_obj_set_style_shadow_spread(p, 1, 0);
    lv_obj_set_style_shadow_opa(p, LV_OPA_80, 0);
    return p;
}

lv_obj_t *ui_fut_stage_pill(lv_obj_t *parent, const char *text)
{
    ensure_colors();
    lv_obj_t *p = lv_obj_create(parent);
    /* Pill этапа из макета: синий градиент, светлая обводка, радиус 999. */
    lv_obj_set_height(p, 34);
    lv_obj_set_width(p, 140);
    lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_bg_grad_color(p, c_glass2, 0);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(UI_NEON_CYAN), 0);
    lv_obj_set_style_border_opa(p, LV_OPA_60, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = ui_fut_label(p, text, &cyr_16,
                               lv_color_hex(UI_ON_ACCENT_CONTAINER));
    lv_obj_set_width(l, LV_PCT(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_center(l);
    return p;
}

/* Иконка шапки. boxed — квадрат 26x26 с обводкой (? и fx, как .ovico
 * в макете); иначе — просто символ (Wi-Fi, °C). */
static lv_obj_t *header_icon(lv_obj_t *parent, const char *glyph,
                             const lv_font_t *font, bool boxed,
                             lv_event_cb_t cb, void *ud)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_size(box, boxed ? 26 : 24, boxed ? 26 : 24);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(box, 6, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_style_border_width(box, boxed ? 1 : 0, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(UI_NEON_CYAN), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_70, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = ui_fut_label(box, glyph, font, lv_color_hex(UI_NEON_CYAN));
    lv_obj_center(l);
    if (cb) {
        lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(box, cb, LV_EVENT_CLICKED, ud);
        press_feedback(box);
    }
    return box;
}

lv_obj_t *ui_fut_header(lv_obj_t *parent, const char *title,
                        const char *stage)
{
    ensure_colors();
    lv_obj_t *h = ui_fut_panel(parent);
    lv_obj_set_width(h, LV_PCT(100));
    lv_obj_set_height(h, 72);
    lv_obj_set_flex_flow(h, LV_FLEX_FLOW_ROW);
    /* START, а не SPACE_BETWEEN: при SPACE_BETWEEN flex_grow заголовка
     * игнорируется и блоки наезжают друг на друга. */
    lv_obj_set_flex_align(h, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_ver(h, 8, 0);
    lv_obj_set_style_pad_hor(h, 16, 0);

    lv_obj_t *left = lv_obj_create(h);
    lv_obj_set_size(left, 120, LV_PCT(100));
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_style_pad_gap(left, 10, 0);
    lv_obj_clear_flag(left, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(left, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_status_dot = ui_fut_dot(left, c_green, 13);
    s_status_lbl = ui_fut_label(left, "ГОТОВ", &cyr_18, c_white);
    /* Заголовок ограничен по ширине: длинные названия («Безопасность /
     * E-STOP») больше не выдавливают правый блок за границу экрана. */
    lv_obj_t *title_lbl = ui_fut_label(h, title, &cyr_24, c_white);
    /* Ширина фиксирована под место между блоками: flex_grow в этой шапке
     * не растягивал подпись, и длинные заголовки резались многоточием. */
    lv_obj_set_width(title_lbl, 236);
    lv_obj_set_height(title_lbl, 30);
    lv_label_set_long_mode(title_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_left(title_lbl, 4, 0);
    lv_obj_set_style_pad_right(title_lbl, 4, 0);

    lv_obj_t *right = lv_obj_create(h);
    /* Ширина фиксирована: при SIZE_CONTENT flex сжимал pill и часы в 0. */
    lv_obj_set_size(right, 372, LV_PCT(100));
    lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(right, 0, 0);
    lv_obj_set_style_pad_all(right, 0, 0);
    lv_obj_clear_flag(right, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(right, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(right, 4, 0);

    /* Порядок как в макете: pill этапа → часы → аварии → ? → fx → Wi-Fi → °C */
    ui_fut_stage_pill(right, stage && stage[0] ? stage : "ЭТАП: ТЕЛО");
    s_clock = ui_fut_label(right, "--:--:--", &cyr_18, c_white);
    /* Ширина под "ЧЧ:ММ:СС" в cyr_18: иначе часы переносятся на две строки. */
    lv_obj_set_width(s_clock, 84);
    lv_label_set_long_mode(s_clock, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_clock, LV_TEXT_ALIGN_CENTER, 0);
    ui_fut_clock_tick();

    lv_obj_t *alarm = header_icon(right, LV_SYMBOL_WARNING,
                                  &lv_font_montserrat_16, false,
                                  alarm_click_cb, NULL);
    s_alarm_lbl = lv_obj_get_child(alarm, 0);

    header_icon(right, "?", &cyr_16, true, overlay_event_cb,
                UI_FUT_OVERLAY_HELP);
    header_icon(right, "fx", &cyr_16, true, overlay_event_cb,
                UI_FUT_OVERLAY_CALC);
    header_icon(right, LV_SYMBOL_WIFI, &lv_font_montserrat_16, false,
                wifi_click_cb, NULL);

    /* Термометр в макете — иконка; символьного шрифта нет, оставляем °C. */
    lv_obj_t *temp = ui_fut_label(right, "°C", &cyr_16, c_cyan);
    lv_obj_set_width(temp, 22);
    lv_label_set_long_mode(temp, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(temp, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(temp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(temp, wifi_click_cb, LV_EVENT_CLICKED, NULL);

    return h;
}

lv_obj_t *ui_fut_menu_button(lv_obj_t *parent, const char *icon,
                             const char *title, const char *subtitle,
                             bool active, lv_event_cb_t cb, void *user_data)
{
    ensure_colors();
    lv_obj_t *b = active ? ui_fut_panel_active(parent) : ui_fut_panel(parent);
    /* Карточка меню из макета (.mbtn): иконка 56 px, текст, шеврон. */
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 14, 0);
    lv_obj_set_style_pad_gap(b, 12, 0);
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        press_feedback(b);
    }

    lv_obj_t *ic = lv_obj_create(b);
    lv_obj_set_size(ic, 56, LV_PCT(100));
    lv_obj_set_style_bg_opa(ic, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ic, 0, 0);
    lv_obj_set_style_pad_all(ic, 0, 0);
    lv_obj_clear_flag(ic, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *il = ui_fut_label(ic, icon, &lv_font_montserrat_32,
                                lv_color_hex(UI_HMI_TEXT_SECONDARY));
    lv_obj_center(il);

    lv_obj_t *txt = lv_obj_create(b);
    lv_obj_set_flex_grow(txt, 1);
    lv_obj_set_height(txt, LV_PCT(100));
    lv_obj_set_style_bg_opa(txt, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(txt, 0, 0);
    lv_obj_set_style_pad_all(txt, 0, 0);
    lv_obj_set_style_pad_gap(txt, 8, 0);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(txt, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(txt, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = ui_fut_label(txt, title, &cyr_28, c_white);
    lv_obj_set_width(t, LV_PCT(100));
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

    lv_obj_t *s = ui_fut_label(txt, subtitle, &cyr_16, c_muted);
    lv_obj_set_width(s, LV_PCT(100));
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);

    ui_fut_label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_24,
                 lv_color_hex(UI_HMI_TEXT_SECONDARY));
    return b;
}

lv_obj_t *ui_fut_tile_ex(lv_obj_t *parent, const char *icon, const char *title,
                         const char *subtitle, const char *value, bool active,
                         lv_event_cb_t cb, void *user_data)
{
    ensure_colors();
    lv_obj_t *b = active ? ui_fut_panel_active(parent) : ui_fut_panel(parent);
    /* Плитка из макета (.tile): иконка 32 px слева, три строки справа. */
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(b, 8, 0);
    lv_obj_set_style_pad_gap(b, 6, 0);
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        press_feedback(b);
    }

    /* Иконка 26 px, чтобы длинное имя режима влезало в одну строку. */
    lv_obj_t *ic = ui_fut_label(b, icon, &lv_font_montserrat_20, c_cyan);
    lv_obj_set_width(ic, 26);
    lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *txt = lv_obj_create(b);
    lv_obj_set_flex_grow(txt, 1);
    lv_obj_set_height(txt, LV_PCT(100));
    lv_obj_set_style_bg_opa(txt, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(txt, 0, 0);
    lv_obj_set_style_pad_all(txt, 0, 0);
    lv_obj_set_style_pad_gap(txt, 4, 0);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(txt, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(txt, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = ui_fut_label(txt, title, &cyr_16, c_white);
    lv_obj_set_width(t, LV_PCT(100));
    /* Одна строка с многоточием: иначе длинное имя рвётся по буквам. */
    lv_obj_set_height(t, 22);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

    if (subtitle && subtitle[0]) {
        lv_obj_t *s = ui_fut_label(txt, subtitle, &cyr_12, c_muted);
        lv_obj_set_width(s, LV_PCT(100));
        lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
    }
    if (value && value[0]) {
        lv_obj_t *v = ui_fut_label(txt, value, &cyr_14, c_yellow);
        lv_obj_set_width(v, LV_PCT(100));
        lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    }

    return b;
}

lv_obj_t *ui_fut_tile(lv_obj_t *parent, const char *icon, const char *title,
                      const char *subtitle, bool active,
                      lv_event_cb_t cb, void *user_data)
{
    return ui_fut_tile_ex(parent, icon, title, subtitle, NULL, active, cb,
                          user_data);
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
        if (strcmp(lv_label_get_text(s_clock), "--:--:--") != 0)
            lv_label_set_text(s_clock, "--:--:--");
        return;
    }
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    /* Тик 5 раз в секунду, а меняется раз в секунду: без этой проверки
     * метка инвалидируется впустую и шапка «помаргивает». */
    if (strcmp(lv_label_get_text(s_clock), buf) != 0)
        lv_label_set_text(s_clock, buf);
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
    char buf[24];
    ui_fut_value_apply_cb_t on_apply;
    void *user_data;
} edit_popup_t;

static edit_popup_t s_edit;

static void edit_close(void);
static void edit_apply_cb(lv_event_t *e);

static void edit_update_label(void)
{
    if (!s_edit.value_lbl) return;
    char buf[48];
    snprintf(buf, sizeof(buf), "%s%s", s_edit.buf,
             s_edit.suffix[0] ? s_edit.suffix : "");
    lv_label_set_text(s_edit.value_lbl, buf);
}

static void edit_parse_buf(void)
{
    s_edit.value = strtof(s_edit.buf, NULL);
}

static void edit_key_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m);
    const char *txt = lv_btnmatrix_get_btn_text(m, id);
    if (!txt) return;

    if (strcmp(txt, "ОТМЕНА") == 0) {
        edit_close();
        return;
    }
    if (strcmp(txt, "ОК") == 0) {
        edit_parse_buf();
        if (s_edit.value < s_edit.min) s_edit.value = s_edit.min;
        if (s_edit.value > s_edit.max) s_edit.value = s_edit.max;
        edit_apply_cb(NULL);
        return;
    }
    if (strcmp(txt, "C") == 0) {
        size_t n = strlen(s_edit.buf);
        if (n > 0) s_edit.buf[n - 1] = '\0';
        edit_parse_buf();
        edit_update_label();
        return;
    }
    if (strcmp(txt, ".") == 0) {
        if (s_edit.decimals <= 0 || strchr(s_edit.buf, '.')) return;
        if (s_edit.buf[0] == '\0') {
            snprintf(s_edit.buf, sizeof(s_edit.buf), "0.");
        } else {
            size_t n = strlen(s_edit.buf);
            if (n + 1 < sizeof(s_edit.buf)) {
                s_edit.buf[n] = '.';
                s_edit.buf[n + 1] = '\0';
            }
        }
        edit_update_label();
        return;
    }
    if (strcmp(txt, "-") == 0) {
        if (s_edit.min >= 0) return;
        if (s_edit.buf[0] == '-') {
            memmove(s_edit.buf, s_edit.buf + 1, strlen(s_edit.buf));
        } else {
            size_t n = strlen(s_edit.buf);
            if (n + 2 < sizeof(s_edit.buf)) {
                memmove(s_edit.buf + 1, s_edit.buf, n + 1);
                s_edit.buf[0] = '-';
            }
        }
        edit_parse_buf();
        edit_update_label();
        return;
    }
    /* цифра */
    size_t n = strlen(s_edit.buf);
    if (n + 2 < sizeof(s_edit.buf)) {
        s_edit.buf[n] = txt[0];
        s_edit.buf[n + 1] = '\0';
        edit_parse_buf();
        edit_update_label();
    }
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
    lv_obj_set_size(panel, 430, 400);
    lv_obj_center(panel);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    /* stop click propagation to overlay */
    lv_obj_add_event_cb(panel, edit_noop_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *t = ui_fut_label(panel, title ? title : "ЗНАЧЕНИЕ", &cyr_20, c_white);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 4);

    snprintf(s_edit.buf, sizeof(s_edit.buf), "%.*f", s_edit.decimals,
             (double)s_edit.value);
    s_edit.value_lbl = ui_fut_label(panel, "", &cyr_32, c_cyan);
    lv_obj_align(s_edit.value_lbl, LV_ALIGN_TOP_MID, 0, 30);
    edit_update_label();

    static const char *keymap[] = {
        "7", "8", "9", "\n",
        "4", "5", "6", "\n",
        "1", "2", "3", "\n",
        "-", "0", ".", "\n",
        "C", "ОТМЕНА", "ОК", NULL
    };
    lv_obj_t *pad = lv_btnmatrix_create(panel);
    lv_obj_set_size(pad, 400, 300);
    lv_obj_align(pad, LV_ALIGN_TOP_MID, 0, 72);
    lv_btnmatrix_set_map(pad, keymap);
    lv_obj_set_style_radius(pad, UI_CARD_R, 0);
    lv_obj_set_style_bg_color(pad, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_width(pad, 0, 0);
    lv_obj_set_style_pad_all(pad, 4, 0);
    lv_obj_set_style_pad_gap(pad, 4, 0);
    lv_obj_set_style_bg_color(pad, lv_color_hex(UI_HMI_TILE_BG), LV_PART_ITEMS);
    lv_obj_set_style_border_color(pad, lv_color_hex(UI_HMI_BORDER), LV_PART_ITEMS);
    lv_obj_set_style_border_width(pad, 1, LV_PART_ITEMS);
    lv_obj_set_style_radius(pad, UI_CARD_R, LV_PART_ITEMS);
    lv_obj_set_style_text_color(pad, c_white, LV_PART_ITEMS);
    lv_obj_set_style_text_font(pad, &cyr_18, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(pad, lv_color_hex(UI_NEON_BLUE),
                              LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(pad, edit_key_cb, LV_EVENT_VALUE_CHANGED, NULL);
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
