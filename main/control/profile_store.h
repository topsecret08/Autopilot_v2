#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// NVS-хранилище профилей оборудования (v2.2).
// namespace "profiles", ключи "prof_<0..7>", "name_<0..7>", "active".

#define PROFILE_STORE_SLOTS     8
#define PROFILE_STORE_NAME_MAX  33 /* 32 chars + NUL */

esp_err_t profile_store_init(void);

// Возвращает число сохранённых профилей и заполняет имена (могут быть NULL).
int profile_store_list(char names[][PROFILE_STORE_NAME_MAX], int max);

// Индекс активного профиля или -1.
int profile_store_active(void);

// Сохранить текущие 11 параметров в слот. name может быть NULL — тогда
// используется имя "Profile N" (для существующего слота имя сохраняется).
esp_err_t profile_store_save(int slot, const char *name);

// Применить профиль из слота в рабочую память и сделать его активным.
esp_err_t profile_store_load(int slot);

esp_err_t profile_store_delete(int slot);

// Переименовать сохранённый профиль (имя до 31 символа).
esp_err_t profile_store_rename(int slot, const char *name);

// Прочитать имя слота. ESP_ERR_NOT_FOUND, если слот пуст.
esp_err_t profile_store_get_name(int slot, char *out, size_t max);