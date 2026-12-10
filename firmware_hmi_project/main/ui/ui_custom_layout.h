#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "lvgl.h"

/*
 * Пользовательские экраны из конструктора (tools/hmi_designer).
 *
 * Схема лежит на TF-карте: /sdcard/layouts/<имя>/layout.json + assets/ (PNG).
 * Выбор экрана для режима хранится в NVS (ui/screen_<mode>, строка).
 * Если SD нет или схемы нет — используется штатный дашборд.
 */

/* Имя схемы для режима, если она есть на карте. false — нет/недоступна. */
bool ui_custom_layout_name(int mode, char *out, size_t len);

/* Режим, для которого при старте нужно открыть пользовательскую схему, или -1. */
int ui_custom_layout_start_mode(void);

/* Создать и показать экран схемы для режима (или по имени). */
lv_obj_t *ui_custom_layout_create(int mode);
lv_obj_t *ui_custom_layout_create_named(const char *name, int mode);

/* Открыть схему по имени (действие «Открыть экран» на кнопке). */
void ui_custom_layout_open(const char *name, int mode);

/* Список схем на карте (имена каталогов с layout.json). Возвращает число. */
int ui_custom_layout_list(char names[][64], int max);

/* Открытие по имени из действия «Открыть экран» (pending + nav). */
const char *ui_custom_layout_pending(void);
void ui_custom_layout_delete_popup(void);
