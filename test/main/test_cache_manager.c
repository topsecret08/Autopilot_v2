#include "unity.h"

#include "ai/cache_manager.h"

#include <stdlib.h>
#include <string.h>

// Таблица тяжёлых записей в cache_manager.c имеет фиксированный размер
// (HEAVY_MAX = 16). Раньше при полной таблице cache_put вызывал
// cache_evict_until(1), который ничего не освобождал, пока занятая память
// была ниже лимита в 2 МБ. Тогда 17-й экран писал в s_heavy[16] за границу
// массива и затирал соседние статические переменные.
// Тесты ниже проверяют, что 17-я и следующие записи остаются в таблице.

#define CACHE_LIMIT (64u * 1024u)
#define HEAVY_MAX   16
#define BLOB_SIZE   100u

static void *make_blob(size_t size, uint8_t fill) {
    uint8_t *p = malloc(size);
    if (p) memset(p, fill, size);
    return p;
}

static int count_live_screens(int first, int last) {
    int live = 0;
    for (int i = first; i <= last; i++)
        if (cache_get((screen_id_t)i, NULL)) live++;
    return live;
}

TEST_CASE("cache table keeps 17+ screens inside s_heavy", "[cache]") {
    cache_init(CACHE_LIMIT);
    cache_clear();
    cache_set_enabled(true);

    snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.screen = SCR_PROCESS;
    TEST_ASSERT_TRUE(cache_snapshot_put(&snap));

    // 32 разных экрана — это больше HEAVY_MAX на 16 записей.
    for (int i = 1; i <= 32; i++) {
        void *blob = make_blob(BLOB_SIZE, (uint8_t)i);
        TEST_ASSERT_NOT_NULL(blob);
        TEST_ASSERT_TRUE(cache_put((screen_id_t)i, blob, BLOB_SIZE, 10));
    }

    // Таблица не должна вырасти больше HEAVY_MAX, а учёт байт должен сходиться.
    TEST_ASSERT_EQUAL_INT(HEAVY_MAX, count_live_screens(1, 32));
    TEST_ASSERT_TRUE(cache_used_bytes() <= CACHE_LIMIT);
    TEST_ASSERT_EQUAL_UINT(HEAVY_MAX * BLOB_SIZE, cache_used_bytes());

    // Каждая живая запись целая: размер и содержимое те же, что при записи.
    for (int i = 1; i <= 32; i++) {
        size_t size = 0;
        uint8_t *p = cache_get((screen_id_t)i, &size);
        if (!p) continue;
        TEST_ASSERT_EQUAL_UINT(BLOB_SIZE, size);
        TEST_ASSERT_EQUAL_UINT8((uint8_t)i, p[0]);
        TEST_ASSERT_EQUAL_UINT8((uint8_t)i, p[BLOB_SIZE - 1]);
    }

    // Запись за границу s_heavy затирала бы и соседнюю таблицу снимков.
    TEST_ASSERT_NOT_NULL(cache_snapshot_get(SCR_PROCESS));

    cache_clear();
    TEST_ASSERT_EQUAL_UINT(0, cache_used_bytes());
}

TEST_CASE("cache table respects byte limit with big screens", "[cache]") {
    cache_init(CACHE_LIMIT);
    cache_clear();
    cache_set_enabled(true);

    for (int round = 0; round < 3; round++) {
        for (int i = 1; i <= 20; i++) {
            void *blob = make_blob(4096, (uint8_t)i);
            TEST_ASSERT_NOT_NULL(blob);
            if (!cache_put((screen_id_t)i, blob, 4096, 5)) free(blob);
        }
    }

    size_t total = 0;
    int live = 0;
    for (int i = 1; i <= 20; i++) {
        size_t size = 0;
        if (!cache_get((screen_id_t)i, &size)) continue;
        live++;
        total += size;
    }

    TEST_ASSERT_TRUE(cache_used_bytes() <= CACHE_LIMIT);
    TEST_ASSERT_TRUE(live <= HEAVY_MAX);
    TEST_ASSERT_EQUAL_UINT(total, cache_used_bytes());
}
