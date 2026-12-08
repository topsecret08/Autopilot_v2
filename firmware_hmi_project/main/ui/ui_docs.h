#pragma once

#include "lvgl.h"
#include "ui_generated.h"

/*
 * Контент со SD-карты: справка (/sdcard/help, файлы NN_name.md) и
 * калькуляторы (/sdcard/calc, файлы NAME.json).
 *
 * Раньше любые leaf-экраны рисовались одной заглушкой
 * «Данные появятся после подключения телеметрии» — даже справка и
 * калькуляторы, хотя файлы уже лежат на карте.
 */

/* Экран справки: индекс статей или конкретная статья. */
lv_obj_t *ui_docs_help_create(ui_gen_screen_t id);

/* Экран калькулятора, привязанного к одному из листовых пунктов меню. */
lv_obj_t *ui_docs_calc_create(ui_gen_screen_t id);

/* Универсальный калькулятор по индексу из списка /sdcard/calc. */
lv_obj_t *ui_docs_calc_file_create(int index);

/* Список калькуляторов на карте (для индекса и меню). */
int ui_docs_calc_count(void);
const char *ui_docs_calc_title(int index);
