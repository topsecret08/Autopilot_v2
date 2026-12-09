#include "unity.h"
#include "column_rise.h"

// 10 шагов в секунду: один вызов = 0.1 с.
static bool feed(column_rise_t *g, float rate_c_s, int seconds, float *t) {
    bool active = false;
    for (int i = 0; i < seconds * 10; i++) {
        *t += rate_c_s * 0.1f;
        active = column_rise_tick(g, *t, 0.1f);
    }
    return active;
}

TEST_CASE("column rise triggers after five seconds of fast growth", "[rise]") {
    column_rise_t g;
    column_rise_init(&g);
    float t = 60.0f;
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
    TEST_ASSERT_TRUE(feed(&g, 6.0f, 2, &t));
}

TEST_CASE("column rise resets after a pause", "[rise]") {
    column_rise_t g;
    column_rise_init(&g);
    float t = 60.0f;
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
    TEST_ASSERT_FALSE(column_rise_tick(&g, t, 0.1f));   // рост остановился
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
}

TEST_CASE("column rise ignores slow growth", "[rise]") {
    column_rise_t g;
    column_rise_init(&g);
    float t = 60.0f;
    TEST_ASSERT_FALSE(feed(&g, 1.0f, 20, &t));
}

TEST_CASE("column rise clears after calm period", "[rise]") {
    column_rise_t g;
    column_rise_init(&g);
    float t = 60.0f;
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
    TEST_ASSERT_TRUE(feed(&g, 6.0f, 2, &t));

    bool active = true;
    for (int i = 0; i < 120; i++) active = column_rise_tick(&g, t, 0.1f);
    TEST_ASSERT_FALSE(active);
}

TEST_CASE("column rise treats lost sensor as no growth", "[rise]") {
    column_rise_t g;
    column_rise_init(&g);
    float t = 60.0f;
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
    TEST_ASSERT_FALSE(column_rise_tick(&g, NAN, 0.1f));
    TEST_ASSERT_FALSE(feed(&g, 6.0f, 4, &t));
}
