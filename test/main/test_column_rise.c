#include "unity.h"
#include "column_rise.h"

// Опрос идёт 10 раз в секунду, как в ctrl_safety. Датчик 1-Wire обновляется
// редко: между новыми показаниями функция получает то же значение и ту же
// метку времени.
#define POLL_HZ 10
#define US(x)   ((int64_t)((x) * 1000000.0))

typedef struct {
    column_rise_t g;
    float         t;
    int64_t       us;   // время последнего показания датчика
} rig_t;

static void rig_start(rig_t *r) {
    column_rise_init(&r->g);
    r->t = 60.0f;
    r->us = US(1.0);           // устройство уже работает
    // Первое показание: только задаёт точку отсчёта.
    (void)column_rise_sample(&r->g, r->t, r->us, r->us);
}

// Одно новое показание через interval_s. Между ним и предыдущим опрос
// получает кэш. dtemp — прирост температуры за интервал.
static bool new_sample(rig_t *r, float dtemp, float interval_s) {
    int64_t prev_us = r->us;
    bool active = false;
    for (int i = 1; i < (int)(interval_s * POLL_HZ); i++) {
        int64_t now = prev_us + US(interval_s * (float)i / POLL_HZ);
        active = column_rise_sample(&r->g, r->t, prev_us, now);
    }
    r->t += dtemp;
    r->us = prev_us + US(interval_s);
    return column_rise_sample(&r->g, r->t, r->us, r->us);
}

static bool feed(rig_t *r, float dtemp, float interval_s, int count) {
    bool active = false;
    for (int i = 0; i < count; i++) active = new_sample(r, dtemp, interval_s);
    return active;
}

TEST_CASE("column rise triggers after five seconds of fast growth", "[rise]") {
    rig_t r;
    rig_start(&r);
    // 6 °C/с при частых показаниях: 10 раз в секунду по 0.6 °C.
    TEST_ASSERT_FALSE(feed(&r, 0.6f, 0.1f, 40));
    TEST_ASSERT_TRUE(feed(&r, 0.6f, 0.1f, 20));
}

TEST_CASE("column rise uses real interval of rare samples", "[rise]") {
    rig_t r;
    rig_start(&r);
    // 1-Wire отдаёт показание раз в 2 с: +12 °C за 2 с = 6 °C/с.
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));   // 4 с роста < 5 с
    TEST_ASSERT_TRUE(feed(&r, 12.0f, 2.0f, 1));    // 6 с роста >= 5 с
}

TEST_CASE("column rise ignores cache between rare samples", "[rise]") {
    rig_t r;
    rig_start(&r);
    // Три секунды опроса без нового показания: значения из кэша не должны
    // ни обнулять накопление, ни срабатывать сами по себе.
    TEST_ASSERT_FALSE(new_sample(&r, 12.0f, 2.0f));
    bool active = false;
    for (int i = 1; i <= POLL_HZ * 3; i++) {
        int64_t now = r.us + US((float)i / POLL_HZ);
        active = column_rise_sample(&r.g, r.t, r.us, now);
    }
    TEST_ASSERT_FALSE(active);
    // Кэш не обнулил накопление: рост продолжается со 2 с.
    TEST_ASSERT_FALSE(new_sample(&r, 12.0f, 2.0f));
    TEST_ASSERT_TRUE(new_sample(&r, 12.0f, 2.0f));
}

TEST_CASE("column rise needs continuous growth with rare samples", "[rise]") {
    rig_t r;
    rig_start(&r);
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));
    // Одно спокойное показание рвёт накопление.
    TEST_ASSERT_FALSE(new_sample(&r, 0.0f, 2.0f));
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));
}

TEST_CASE("column rise ignores slow growth", "[rise]") {
    rig_t r;
    rig_start(&r);
    // +2 °C за 2 с = 1 °C/с: медленный рост.
    TEST_ASSERT_FALSE(feed(&r, 2.0f, 2.0f, 10));
}

TEST_CASE("column rise clears after calm period", "[rise]") {
    rig_t r;
    rig_start(&r);
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));
    TEST_ASSERT_TRUE(feed(&r, 12.0f, 2.0f, 1));

    // Спокойные показания раз в 2 с: 10 с спокойствия — это 5 показаний.
    TEST_ASSERT_TRUE(feed(&r, 0.0f, 2.0f, 4));
    TEST_ASSERT_FALSE(feed(&r, 0.0f, 2.0f, 1));
}

TEST_CASE("column rise treats lost sensor as no growth", "[rise]") {
    rig_t r;
    rig_start(&r);
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));
    TEST_ASSERT_FALSE(column_rise_sample(&r.g, NAN, 0, r.us));
    TEST_ASSERT_FALSE(feed(&r, 12.0f, 2.0f, 2));
}
