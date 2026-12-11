#pragma once

// Физическая индикация и зуммер без LVGL.
// Работает в headless-сборке контроллера; ui_physical.c (LCD-вариант)
// в текущей конфигурации не компилируется.

void hal_status_io_init(void);
void hal_status_io_task(void *arg);
