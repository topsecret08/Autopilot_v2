#pragma once

#include <stdint.h>
#include "lvgl.h"

/* Общие элементы стиля "Futuristic industrial control panel". */

lv_obj_t *ui_fut_panel(lv_obj_t *parent);
void ui_fut_set_text_size(int size);
lv_obj_t *ui_fut_panel_active(lv_obj_t *parent);
lv_obj_t *ui_fut_label(lv_obj_t *parent, const char *txt,
                       const lv_font_t *font, lv_color_t color);
lv_obj_t *ui_fut_dot(lv_obj_t *parent, lv_color_t color, int size);
lv_obj_t *ui_fut_header(lv_obj_t *parent, const char *title,
                        const char *stage);
lv_obj_t *ui_fut_menu_button(lv_obj_t *parent, const char *icon,
                             const char *title, const char *subtitle,
                             bool active, lv_event_cb_t cb, void *user_data);
/* Плитка сетки: иконка слева, заголовок и подпись справа — как в HTML-макете
 * (hmi_more.html, .tile). Высота задаётся родителем. */
lv_obj_t *ui_fut_tile(lv_obj_t *parent, const char *icon, const char *title,
                      const char *subtitle, bool active,
                      lv_event_cb_t cb, void *user_data);
/* То же, но с третьей строкой значения (статус режима, уставка). */
lv_obj_t *ui_fut_tile_ex(lv_obj_t *parent, const char *icon, const char *title,
                         const char *subtitle, const char *value, bool active,
                         lv_event_cb_t cb, void *user_data);
lv_obj_t *ui_fut_stage_pill(lv_obj_t *parent, const char *text);

/* Глобальные иконки в шапке: ? — справка, fx — калькуляторы. */
typedef void (*ui_fut_overlay_cb_t)(void *user_data);
#define UI_FUT_OVERLAY_HELP  ((void *)(intptr_t)0)
#define UI_FUT_OVERLAY_CALC  ((void *)(intptr_t)1)
void ui_fut_set_overlay_cb(ui_fut_overlay_cb_t cb);

/* Текущее время в шапке. Вызывать 1 раз/сек из main loop. */
void ui_fut_clock_tick(void);
/* Если время берётся из telemetry, а не из локального RTC. */
void ui_fut_clock_set_epoch(uint32_t epoch);

/* Popup ручного ввода: +/- по последнему разряду (step = 10^-decimals). */
typedef void (*ui_fut_value_apply_cb_t)(float value, void *user_data);
/* Экранная клавиатура (скрыта, пока поле не в фокусе). */
lv_obj_t *ui_fut_keyboard(lv_obj_t *scr, lv_keyboard_mode_t mode);
void ui_fut_keyboard_bind(lv_obj_t *kb, lv_obj_t *ta);

void ui_fut_edit_value(const char *title, float value, float min, float max,
                       int decimals, const char *suffix,
                       ui_fut_value_apply_cb_t on_apply, void *user_data);
