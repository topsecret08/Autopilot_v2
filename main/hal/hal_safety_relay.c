#include "hal_safety_relay.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"

static const char *TAG = "S_RELAY";

static int g_pin = -1;
static uint32_t g_timeout_ms = 1000;
static volatile int64_t g_last_hb_us;
static volatile bool g_forced_open;
static volatile bool g_closed;
static bool g_ready;
static esp_timer_handle_t g_wd;

static int closed_level(void) {
#if SAFETY_RELAY_ACTIVE_LOW
    return 0;
#else
    return 1;
#endif
}

static int open_level(void) {
#if SAFETY_RELAY_ACTIVE_LOW
    return 1;
#else
    return 0;
#endif
}

static void relay_open_gpio(void) {
    if (g_pin >= 0) gpio_set_level((gpio_num_t)g_pin, open_level());
}

static void relay_close_gpio(void) {
    if (g_pin >= 0) gpio_set_level((gpio_num_t)g_pin, closed_level());
}

// Страховка: heartbeat взводит one-shot таймер. Если safety-задача
// остановилась/зависла, таймер истекает и реле размыкается независимо от
// того, продолжает ли работать FreeRTOS-планировщик таймеров.
static void relay_wd_cb(void *arg) {
    (void)arg;
    g_closed = false;
    relay_open_gpio();
}

esp_err_t hal_safety_relay_init(int gpio_pin, uint32_t timeout_ms) {
    g_pin = gpio_pin;
    g_timeout_ms = timeout_ms > 0 ? timeout_ms : 1000;
    g_last_hb_us = 0;
    g_forced_open = false;
    g_closed = false;
    g_ready = false;

    if (gpio_pin < 0) {
        ESP_LOGW(TAG, "safety relay disabled (GPIO -1)");
        return ESP_OK;
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio_pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) return err;

    relay_open_gpio();  // fail-safe: старт разомкнут
    g_ready = true;

    const esp_timer_create_args_t args = {
        .callback = relay_wd_cb,
        .name = "srelay_wd",
    };
    err = esp_timer_create(&args, &g_wd);
    if (err != ESP_OK) {
        g_ready = false;
        return err;
    }
    return ESP_OK;
}

void hal_safety_relay_heartbeat(void) {
    if (!g_ready || g_forced_open) return;
    g_last_hb_us = esp_timer_get_time();
    relay_close_gpio();
    g_closed = true;
    if (g_wd) {
        esp_timer_stop(g_wd);
        esp_timer_start_once(g_wd, (uint64_t)g_timeout_ms * 1000ULL);
    }
}

bool hal_safety_relay_is_closed(void) {
    return g_ready && g_closed &&
           safety_relay_should_close(esp_timer_get_time(), g_last_hb_us,
                                     g_timeout_ms, g_forced_open);
}

bool hal_safety_relay_is_forced(void) { return g_forced_open; }

bool hal_safety_relay_is_enabled(void) { return g_ready; }

esp_err_t hal_safety_relay_rearm(void) {
    if (g_pin < 0) return ESP_OK;  // реле не установлено
    g_forced_open = false;
    g_last_hb_us = 0;              // закроется только со свежим heartbeat
    g_closed = false;
    if (g_wd) esp_timer_stop(g_wd);
    relay_open_gpio();
    return ESP_OK;
}

void hal_safety_relay_force_open(void) {
    g_forced_open = true;
    g_closed = false;
    if (g_wd) esp_timer_stop(g_wd);
    relay_open_gpio();
}
