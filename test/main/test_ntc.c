#include "unity.h"

#include "hal/ntc.h"

#include <math.h>

// Проверяем чистую математику NTC: делитель и Beta-уравнение.

TEST_CASE("ntc: середина делителя это 25 C", "[ntc]") {
    float v = NTC_VREF / 2.0f;
    float r = ntc_ohms_from_voltage(v, NTC_VREF, NTC_R_SERIES);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, NTC_R25, r);

    float t = ntc_beta_celsius(NTC_R25, NTC_R25, NTC_BETA);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, t);

    float via = ntc_voltage_to_celsius(v, NTC_VREF, NTC_R_SERIES,
                                       NTC_R25, NTC_BETA);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 25.0f, via);
}

TEST_CASE("ntc: холодный канал около -19 C", "[ntc]") {
    float cold = ntc_beta_celsius(100000.0f, NTC_R25, NTC_BETA);
    TEST_ASSERT_TRUE(cold < -15.0f);
    TEST_ASSERT_TRUE(cold > -25.0f);
}

TEST_CASE("ntc: обрыв и короткое замыкание это NAN", "[ntc]") {
    TEST_ASSERT_TRUE(isnan(ntc_ohms_from_voltage(0.0f, NTC_VREF,
                                                 NTC_R_SERIES)));
    TEST_ASSERT_TRUE(isnan(ntc_ohms_from_voltage(NTC_VREF, NTC_VREF,
                                                 NTC_R_SERIES)));
    TEST_ASSERT_TRUE(isnan(ntc_beta_celsius(NAN, NTC_R25, NTC_BETA)));
    TEST_ASSERT_TRUE(isnan(ntc_beta_celsius(NTC_R25, 0.0f, NTC_BETA)));
    TEST_ASSERT_TRUE(isnan(ntc_beta_celsius(NTC_R25, NTC_R25, 0.0f)));
}
