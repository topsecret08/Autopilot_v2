#pragma once

#include "lvgl.h"
#include "ui_generated.h"

/*
 * Единый рендер экранов проектного дерева ui_tree/menu_tree.json.
 *
 * ui_generated.c только выбирает, какую функцию вызвать по id/названию,
 * а саму вёрстку и наполнение строит этот модуль: узлы-меню показывают
 * сетку дочерних экранов, листья — реальные данные по семействам
 * (dash/charts/journal/alarms/report/params/equipment/limits/recipes/
 * prep/diag/sys). Источники: телеметрия CAN, SD-карта, настройки в NVS,
 * состояние и версии ESP-IDF. Заглушек «данные появятся после подключения
 * телеметрии» в дереве больше нет.
 */
lv_obj_t *ui_gen_content_create(ui_gen_screen_t id);

/* Своя схема режима: рисуется из /sdcard/schemes/modes.json. */
lv_obj_t *ui_gen_custom_scheme_create(void);

/* Этап A2: последний экран/режим в NVS (ui/screen, ui/mode). */
void ui_state_note_screen(ui_gen_screen_t id);
ui_gen_screen_t ui_state_start_screen(void);
ui_gen_screen_t ui_state_alarms_screen(void);
bool ui_state_settings_swipe(int delta);
