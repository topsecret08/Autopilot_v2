#include "unity.h"

#include "hal/sensor_trim.h"

#include <math.h>

// Поправки датчиков: по умолчанию ничего не меняют, линейная модель и сброс.

TEST_CASE("sensor_trim: по умолчанию показания не меняются", "[trim]") {
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.25f,
                             sensor_trim_apply_lin(1.25f,
                                                   sensor_trim_pressure()));
    TEST_ASSERT_TRUE(isnan(sensor_trim_apply_lin(NAN,
                                                 sensor_trim_pressure())));
}

TEST_CASE("sensor_trim: линейная модель и сброс", "[trim]") {
    sensor_trim_set_pressure(0.5f, 2.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 3.0f,
                             sensor_trim_apply_lin(1.0f,
                                                   sensor_trim_pressure()));

    sensor_trim_set_ntc_offset(3, -0.4f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 24.6f,
                             sensor_trim_apply_ntc(3, 25.0f));

    sensor_trim_reset_all();
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f,
                             sensor_trim_apply_lin(1.0f,
                                                   sensor_trim_pressure()));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 25.0f,
                             sensor_trim_apply_ntc(3, 25.0f));
}

TEST_CASE("sensor_trim: смещение и множитель", "[trim]") {
    sensor_trim_set_xgzp(-0.2f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.3f,
                             sensor_trim_apply_add(0.5f,
                                                   sensor_trim_xgzp()));

    sensor_trim_set_zmpt(0.0f, 1.02f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 232.56f,
                             sensor_trim_apply_mul(228.0f,
                                                   sensor_trim_zmpt()));
}
