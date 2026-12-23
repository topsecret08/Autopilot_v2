#include "hal_status_io.h"
#include "config.h"

#include "core/estop.h"
#include "core/flags.h"
#include "core/state.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_safety.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "STATUS_IO";
static bool s_last_alarm = false;

static void led_write(int gpio, bool on) {
    if (gpio < 0) return;
#if LED_ACTIVE_HIGH
    gpio_set_level((gpio_num_t)gpio, on ? 1 : 0);
#else
    gpio_set_level((gpio_num_t)gpio, on ? 0 : 1);
#endif
}

static void led_init(int gpio, bool initial) {
    if (gpio < 0) return;
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&io) == ESP_OK) led_write(gpio, initial);
}

static void beep(int ms) {
    if (BUZZER_GPIO < 0 || !flags_get_by_key("sound")) return;
    gpio_set_level((gpio_num_t)BUZZER_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(ms));
    gpio_set_level((gpio_num_t)BUZZER_GPIO, 0);
}

void hal_status_io_init(void) {
    led_init(LED_POWER_GPIO, true);
    led_init(LED_HEAT_GPIO, false);
    led_init(LED_ALARM_GPIO, false);

    if (BUZZER_GPIO >= 0) {
        gpio_config_t io = {
            .pin_bit_mask = 1ULL << BUZZER_GPIO,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
        gpio_set_level((gpio_num_t)BUZZER_GPIO, 0);
    }
    ESP_LOGI(TAG, "LED pwr=%d heat=%d alarm=%d buzzer=%d",
             LED_POWER_GPIO, LED_HEAT_GPIO, LED_ALARM_GPIO, BUZZER_GPIO);
}

void hal_status_io_task(void *arg) {
    (void)arg;
    while (1) {
        process_state_t snapshot;
        state_snapshot(&snapshot);
        bool alarm = !ctrl_safety_ok() || estop_is_pressed() ||
                     snapshot.emergency;
        bool heating = ctrl_heater_get_percent() > 0.5f;

        led_write(LED_POWER_GPIO, true);
        led_write(LED_HEAT_GPIO, heating && !alarm);
        led_write(LED_ALARM_GPIO, alarm);

        if (alarm && !s_last_alarm) {
            /* Три коротких сигнала на новую аварию; звук отключается флагом. */
            beep(150);
            vTaskDelay(pdMS_TO_TICKS(100));
            beep(150);
            vTaskDelay(pdMS_TO_TICKS(100));
            beep(300);
        }
        s_last_alarm = alarm;

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
