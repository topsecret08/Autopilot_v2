#pragma once
#include <stdbool.h>

// Правила разгона: основной ТЭН уходит на заданную мощность, второй ТЭН
// (GPA6, 3-фазное SSR) включается. Разгон прекращается по первому
// достигнутому порогу. Порог 0 означает «этот датчик не проверять».

#define BOOST_POWER_DEFAULT_PCT       50.0f
#define BOOST_STOP_CUBE_DEFAULT_C     70.0f
#define BOOST_STOP_COLUMN_DEFAULT_C   80.0f

bool boost_temp_reached(float cube_c, float column_c,
                        float stop_cube_c, float stop_column_c);
