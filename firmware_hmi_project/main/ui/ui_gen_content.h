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

/* Этап A2: последний экран/режим в NVS (ui/screen, ui/mode). */
void ui_state_note_screen(ui_gen_screen_t id);
ui_gen_screen_t ui_state_start_screen(void);
ui_gen_screen_t ui_state_alarms_screen(void);
bool ui_state_settings_swipe(int delta);

/* Пользовательский экран режима: NVS ui/screen_<mode> (пусто = дашборд). */
void ui_state_layout_store(int mode, const char *name);
void ui_state_mode_select(int mode);
