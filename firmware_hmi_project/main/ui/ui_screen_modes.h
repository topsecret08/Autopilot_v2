#pragma once

#include "lvgl.h"

/**
 * Экран выбора режима процесса.
 *
 * on_select — обработчик главного меню; используется кнопкой «Назад» и
 * рабочими экранами, чтобы сохранить навигацию после запуска режима.
 */
lv_obj_t *ui_screen_modes_create(lv_event_cb_t on_select);
