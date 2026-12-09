#include "boost_logic.h"

#include <math.h>

bool boost_temp_reached(float cube_c, float column_c,
                        float stop_cube_c, float stop_column_c) {
    if (stop_cube_c > 0.0f && isfinite(cube_c) && cube_c >= stop_cube_c)
        return true;
    if (stop_column_c > 0.0f && isfinite(column_c) && column_c >= stop_column_c)
        return true;
    return false;
}
