#pragma once
#include <stdbool.h>
#include "esp_err.h"

// Разгон: основной ТЭН уходит на мощность разгона (параметр, по умолчанию
// 50 %), второй ТЭН (MCP23017 GPA6) включается. Разгон останавливается:
//   * вручную;
//   * по первому достигнутому порогу — температура куба или колонны;
//   * при остановке процесса, аварии, E-STOP или потере датчиков.
// Остановка возвращает нагрев под управление режима/ручного значения.

esp_err_t ctrl_boost_init(void);
esp_err_t ctrl_boost_start(void);
void      ctrl_boost_stop(const char *reason);
void      ctrl_boost_poll(void);          // вызывать периодически (safety)

bool        ctrl_boost_active(void);
const char *ctrl_boost_stop_reason(void);
