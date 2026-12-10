#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Навигация HMI с историей (назад/вперёд) для жестов.
 *
 * Экраны бывают двух видов: сгенерированные из menu_tree.json (kind = GEN,
 * id = ui_gen_screen_t) и ручные (params, profiles, pid, ota, net, recipes,
 * modes). Модуль хранит стек «откуда пришли» и стек «куда вернуться»,
 * поэтому свайп вправо работает как кнопка «назад» в Android, а свайп
 * влево — как «вперёд».
 *
 * Создание экранов выполняет колбэк, зарегистрированный через ui_nav_bind():
 * сам модуль ничего не знает про LVGL и не создаёт объекты.
 */

typedef enum {
    UI_TARGET_GEN = 0,   /* id = ui_gen_screen_t */
    UI_TARGET_MODES,
    UI_TARGET_PARAMS,
    UI_TARGET_PROFILES,
    UI_TARGET_PID,
    UI_TARGET_OTA,
    UI_TARGET_NET,
    UI_TARGET_RECIPES,
    UI_TARGET_CALC,      /* id = index в списке /sdcard/calc (ui_docs) */
    UI_TARGET_CUSTOM,    /* id = режим, 0xFE = схема по имени в pending */
} ui_target_kind_t;

typedef struct {
    uint8_t kind;        /* ui_target_kind_t */
    uint16_t id;
} ui_target_t;

/* Показать экран (создать и активировать) — реализуется в main.c. */
void ui_nav_bind(void (*show)(ui_target_t target));

/* Стартовый экран без записи в историю. */
void ui_nav_reset(ui_target_t initial);

/* Пользовательский переход: текущий экран уходит в стек «назад». */
void ui_nav_show(ui_target_t target);

/* Возврат / повтор перехода. Возвращают false, если стек пуст. */
bool ui_nav_back(void);
bool ui_nav_forward(void);

bool ui_nav_can_back(void);
bool ui_nav_can_forward(void);
ui_target_t ui_nav_current(void);
