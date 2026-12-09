#include "unity.h"

#include "ai/page_predictor.h"
#include "ai/action_predictor.h"

#include <math.h>

// Счётчики в предсказателях — uint16. Без защиты они переполняются после
// 65 535 наблюдений: next_count и total в page_predictor.c, count в
// action_predictor.c. Тогда conf = count / total делит на ноль.
// Тесты ниже прокручивают счётчики через этот предел.

#define COUNTER_WRAP 65536

TEST_CASE("page predictor total does not wrap to zero", "[predictor]") {
    predictor_init();
    predictor_reset();

    // Занимаем все 4 места слота разными экранами.
    screen_id_t fill[4] = { SCR_GRAPHS, SCR_STATS, SCR_LOGS, SCR_SCHEME };
    for (int i = 0; i < 4; i++)
        predictor_observe(SCR_MAIN_MENU, SCR_PROCESS, fill[i]);

    // Доводим total до 65 535 повторами одного перехода.
    for (int i = 0; i < COUNTER_WRAP - 4; i++)
        predictor_observe(SCR_MAIN_MENU, SCR_PROCESS, SCR_GRAPHS);

    // Новый экран в слот уже не влезает, но total всё равно растёт.
    // Без защиты total станет 0, и conf = count / total даст inf.
    predictor_observe(SCR_MAIN_MENU, SCR_PROCESS, SCR_HEATMAP);

    prediction_t p = predictor_predict(SCR_MAIN_MENU, SCR_PROCESS);
    TEST_ASSERT_EQUAL_INT(SCR_GRAPHS, p.next[0]);
    TEST_ASSERT_TRUE(isfinite(p.confidence[0]));
    TEST_ASSERT_TRUE(p.confidence[0] > 0.5f);
    TEST_ASSERT_TRUE(p.confidence[0] <= 1.0f);
}

TEST_CASE("page predictor counts stay valid after many observations", "[predictor]") {
    predictor_init();
    predictor_reset();

    for (int i = 0; i < COUNTER_WRAP; i++)
        predictor_observe(SCR_MAIN_MENU, SCR_PROCESS, SCR_GRAPHS);

    prediction_t p = predictor_predict(SCR_MAIN_MENU, SCR_PROCESS);
    TEST_ASSERT_EQUAL_INT(SCR_GRAPHS, p.next[0]);
    TEST_ASSERT_TRUE(isfinite(p.confidence[0]));
    TEST_ASSERT_TRUE(p.confidence[0] > 0.5f);
    TEST_ASSERT_TRUE(p.confidence[0] <= 1.0f);
}

TEST_CASE("action predictor count does not wrap to zero", "[predictor]") {
    action_predictor_init();
    action_predictor_reset();

    user_action_t a = { SCR_PROCESS, ACT_TOGGLE_ON, 1 };
    for (int i = 0; i < COUNTER_WRAP; i++) action_observe(&a);

    action_prediction_t p = action_predict(SCR_PROCESS);
    TEST_ASSERT_EQUAL_INT(ACT_TOGGLE_ON, p.top[0].action);
    TEST_ASSERT_EQUAL_INT(1, p.top[0].target_id);
    TEST_ASSERT_TRUE(isfinite(p.confidence[0]));
    TEST_ASSERT_TRUE(p.confidence[0] > 0.5f);
    TEST_ASSERT_TRUE(p.confidence[0] <= 1.0f);

    action_predictor_reset();
}

TEST_CASE("action predictor confidence sum stays below one", "[predictor]") {
    action_predictor_init();
    action_predictor_reset();

    // 8 разных действий на одном экране. 8 × 8 192 = 65 536, поэтому
    // сумма uint16 в action_predict переполнилась бы. Меньше итераций —
    // прогон в QEMU укладывается в таймаут.
    for (int loop = 0; loop < COUNTER_WRAP / 8; loop++)
        for (int act = ACT_SLIDER_UP; act <= ACT_INPUT_TEXT; act++) {
            user_action_t a = { SCR_PROCESS, (action_type_t)act, 2 };
            action_observe(&a);
        }

    action_prediction_t p = action_predict(SCR_PROCESS);
    // При переполнении все счётчики обнуляются и уверенность становится 0.
    TEST_ASSERT_TRUE(p.confidence[0] > 0.0f);
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        TEST_ASSERT_TRUE(isfinite(p.confidence[i]));
        TEST_ASSERT_TRUE(p.confidence[i] >= 0.0f);
        TEST_ASSERT_TRUE(p.confidence[i] <= 1.0f);
        sum += p.confidence[i];
    }
    TEST_ASSERT_TRUE(sum <= 1.0001f);

    action_predictor_reset();
}
