#include "hal_1wire.h"
#include "sensor_trust.h"
#include "core/trust_dashboard.h"
#include "core/mem_attr.h"
#include "core/event_bus.h"
#include "temp_filter.h"
#include "sensor_pipeline.h"
#include "zone_consensus.h"
#include "config.h"
#include "core/hw_profile.h"
#include "nvs.h"
#include "onewire_bus.h"
#include "ds18b20.h"
#include "core/events.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "core/watchdog.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_SENSORS   8
#define NOISE_WIN     32
#define DS18B20_CONVERSION_WAIT_MS 800  /* 12 бит: преобразование до 750 мс + запас */
#define CACHE_TTL_US  3000000LL  // данные старше 3 с считаются недостоверными

static const char *TAG = "1WIRE";

static ds18b20_device_handle_t devs[MAX_SENSORS];
static uint8_t rom_codes[MAX_SENSORS][8];
static char    addr_strs[MAX_SENSORS][24];
static int     count = 0;
static int     s_online = 0;

/* ROM -> slot map survives bus loss. hw_profile stores temperature roles by
 * slot index, so a returning sensor MUST get its old index back; otherwise a
 * column probe could become the cube probe after re-enumeration. */
static uint8_t s_known_rom[MAX_SENSORS][8];
static bool    s_known_valid[MAX_SENSORS];

static ds18b20_calib_t calibs[MAX_SENSORS];
static nvs_handle_t nvs;

static LARGE_BSS_ATTR float noise_buf[MAX_SENSORS][NOISE_WIN];
static int   noise_idx[MAX_SENSORS];
static int   noise_fill[MAX_SENSORS];

// Последние значения, обновляемые фоновой задачей.
static float   s_filtered[MAX_SENSORS];
static float   s_calibrated[MAX_SENSORS];
static float   s_latest_cal[MAX_SENSORS];
static int64_t s_update_us[MAX_SENSORS];
static bool    s_have[MAX_SENSORS];
static TempPipeline s_pipe[MAX_SENSORS];
static bool    s_pipe_ready[MAX_SENSORS];
static int64_t s_pipe_source_us[MAX_SENSORS];
static float   s_pipe_out[MAX_SENSORS];
static sensor_trust_t s_trust[MAX_SENSORS];
static bool    s_trust_ready[MAX_SENSORS];
static bool    s_trust_ok[MAX_SENSORS];
static int64_t s_trust_us[MAX_SENSORS];

static onewire_bus_handle_t s_bus = NULL;
static SemaphoreHandle_t s_bus_mtx = NULL;
static SemaphoreHandle_t s_cache_mtx = NULL;
static bool s_nvs_ok = false;

// Ключ калибровки в NVS: 7 байт ROM (family + serial) вместо индекса.
// Индекс меняется при добавлении/перестановке датчиков, ROM — нет.
static void calib_key(int idx, char *out, size_t out_len) {
    if (idx >= 0 && idx < MAX_SENSORS && rom_codes[idx][0] != 0) {
        snprintf(out, out_len, "r%02X%02X%02X%02X%02X%02X%02X",
                 rom_codes[idx][0], rom_codes[idx][1], rom_codes[idx][2],
                 rom_codes[idx][3], rom_codes[idx][4], rom_codes[idx][5],
                 rom_codes[idx][6]);
    } else {
        snprintf(out, out_len, "c%d", idx);
    }
}

// ============================================================
static bool cache_fresh(int idx, int64_t now) {
    if (!s_have[idx]) return false;
    return (now - s_update_us[idx]) < CACHE_TTL_US;
}

// ============================================================
static esp_err_t onewire_bus_open(void) {
    onewire_bus_config_t bc = { .bus_gpio_num = PIN_1WIRE };
    onewire_bus_rmt_config_t rc = { .max_rx_bytes = 10 };
    return onewire_new_bus_rmt(&bc, &rc, &s_bus);
}

// ------------------------------------------------------------------
// Обнаружение/переобнаружение датчиков.
//
// Раньше шина перечислялась только в hal_1wire_init(). Если датчик
// отваливался и возвращался (плохой контакт, просадка питания), прошивка
// продолжала опрашивать мёртвые handle'ы до перезагрузки; если на старте
// датчиков не было — задача не запускалась вовсе. Теперь фоновая задача
// периодически перечисляет шину.
// ------------------------------------------------------------------
static void sensor_slot_reset(int i) {
    if (i < 0 || i >= MAX_SENSORS) return;
    // Кэш читают другие задачи (web/safety) — сбрасываем под его мьютексом.
    if (s_cache_mtx) xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    s_have[i] = false;
    s_update_us[i] = 0;
    s_filtered[i] = -127.0f;
    s_calibrated[i] = -127.0f;
    s_latest_cal[i] = -127.0f;
    s_pipe_ready[i] = false;
    s_pipe_source_us[i] = -1;
    s_pipe_out[i] = -127.0f;
    s_trust_ready[i] = false;
    s_trust_ok[i] = true;
    s_trust_us[i] = 0;
    sensor_trust_init(&s_trust[i]);
    memset(noise_buf[i], 0, sizeof(noise_buf[i]));
    noise_idx[i] = 0;
    noise_fill[i] = 0;
    memset(rom_codes[i], 0, sizeof(rom_codes[i]));
    addr_strs[i][0] = '\0';
    if (s_cache_mtx) xSemaphoreGive(s_cache_mtx);
}

// Вызывать под s_bus_mtx.
static void wire_detach_locked(void) {
    for (int i = 0; i < count; i++) {
        if (devs[i]) {
            ds18b20_del_device(devs[i]);
            devs[i] = NULL;
        }
        sensor_slot_reset(i);
    }
    count = 0;
    if (s_bus) {
        onewire_bus_del(s_bus);
        s_bus = NULL;
    }
}

// Вызывать под s_bus_mtx. Возвращает ESP_OK и count>=0 либо ошибку шины.
static esp_err_t wire_discover_locked(void) {
    if (!s_bus) {
        esp_err_t err = onewire_bus_open();
        if (err != ESP_OK) return err;
    }

    onewire_device_iter_handle_t it;
    esp_err_t err = onewire_new_device_iter(s_bus, &it);
    if (err != ESP_OK) return err;

    int found = 0;
    int max_slot = -1;
    onewire_device_t d;
    while (onewire_device_iter_get_next(it, &d) == ESP_OK && found < MAX_SENSORS) {
        ds18b20_config_t cfg = { };
        ds18b20_device_handle_t dev = NULL;
        if (ds18b20_new_device_from_enumeration(&d, &cfg, &dev) != ESP_OK)
            continue;

        /* onewire_device_t.address хранит ROM ID в порядке байтов шины:
         * байт 0 — family code, 1..6 — серийный номер, 7 — CRC. */
        onewire_device_address_t addr = d.address;
        uint8_t rom[8];
        for (int b = 0; b < 8; b++) rom[b] = (uint8_t)(addr >> (8 * b));

        int slot = -1;
        for (int i = 0; i < MAX_SENSORS; i++) {
            if (s_known_valid[i] && memcmp(s_known_rom[i], rom, 8) == 0) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < MAX_SENSORS; i++) {
                if (!s_known_valid[i]) {
                    slot = i;
                    s_known_valid[i] = true;
                    memcpy(s_known_rom[i], rom, 8);
                    break;
                }
            }
        }
        if (slot < 0) {
            /* All slots are reserved by known sensors that are currently
             * absent. Do not steal their roles. */
            ds18b20_del_device(dev);
            continue;
        }

        sensor_slot_reset(slot);
        devs[slot] = dev;
        memcpy(rom_codes[slot], rom, sizeof(rom));
        /* Полный ROM ID в привычном виде: family code + 6 байт серийного
         * номера, например 28-0000072A8B4C. CRC в UI не показываем. */
        snprintf(addr_strs[slot], sizeof(addr_strs[0]),
                 "%02X-%02X%02X%02X%02X%02X%02X",
                 rom[0], rom[1], rom[2], rom[3], rom[4], rom[5], rom[6]);

        char key[16];
        char legacy[16];
        calib_key(slot, key, sizeof(key));
        snprintf(legacy, sizeof(legacy), "c%d", slot);
        size_t sz = sizeof(ds18b20_calib_t);
        if (!s_nvs_ok || nvs_get_blob(nvs, key, &calibs[slot], &sz) != ESP_OK ||
            sz != sizeof(ds18b20_calib_t)) {
            sz = sizeof(ds18b20_calib_t);
            if (s_nvs_ok &&
                nvs_get_blob(nvs, legacy, &calibs[slot], &sz) == ESP_OK &&
                sz == sizeof(ds18b20_calib_t)) {
                // Миграция со старого ключа по индексу.
                if (nvs_set_blob(nvs, key, &calibs[slot],
                                 sizeof(ds18b20_calib_t)) == ESP_OK) {
                    nvs_erase_key(nvs, legacy);
                }
            } else {
                calibs[slot] = (ds18b20_calib_t){ .offset = 0, .scale = 1.0f, .calibrated = false };
            }
        }

        esp_err_t res_err = ds18b20_set_resolution(devs[slot], DS18B20_RESOLUTION_12B);
        if (res_err != ESP_OK) {
            ESP_LOGW(TAG, "DS18B20 #%d: 12-bit resolution not set: %s",
                     slot, esp_err_to_name(res_err));
        }
        if (slot > max_slot) max_slot = slot;
        found++;
    }
    onewire_del_device_iter(it);
    count = max_slot + 1;
    s_online = found;
    if (s_nvs_ok) nvs_commit(nvs);   /* фиксируем миграцию ключей калибровки */
    return ESP_OK;
}

// Полный цикл: закрыть шину, открыть заново и перечислить датчики.
static esp_err_t wire_recover(void) {
    if (!s_bus_mtx) return ESP_ERR_INVALID_STATE;

    xSemaphoreTake(s_bus_mtx, portMAX_DELAY);
    wire_detach_locked();
    temp_filter_module_init(MAX_SENSORS, FILTER_WINDOW);
    esp_err_t err = wire_discover_locked();
    int n = count;
    xSemaphoreGive(s_bus_mtx);

    if (err != ESP_OK)
        ESP_LOGW(TAG, "1-Wire re-enumeration failed: %s", esp_err_to_name(err));
    else {
        ESP_LOGI(TAG, "1-Wire: %d DS18B20 after re-enumeration", n);
        /* If the controller booted with no probes, roles are still unset.
         * Assign the default cube/column/jacket/tank map once they appear. */
        hw_profile_apply_defaults_if_unset();
    }
    return err;
}

static void sensors_task(void *arg) {
    (void)arg;
    wd_register("sensors", 5000, false);
    int consecutive_fail = 0;
    int64_t next_scan_us = 0;

    while (1) {
        WD_FEED("sensors");

        // Нет датчиков — периодически пробуем найти (шина могла ожить).
        if (count <= 0) {
            int64_t now = esp_timer_get_time();
            if (now >= next_scan_us) {
                next_scan_us = now + 5000000LL;
                if (wire_recover() == ESP_OK && count > 0) {
                    ESP_LOGI(TAG, "1-Wire: %d sensor(s) appeared", count);
                    events_log(EVENT_INFO, "1-Wire: %d sensor(s) appeared", count);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        xSemaphoreTake(s_bus_mtx, portMAX_DELAY);
        esp_err_t err = s_bus ? ds18b20_trigger_temperature_conversion_for_all(s_bus)
                              : ESP_ERR_INVALID_STATE;
        xSemaphoreGive(s_bus_mtx);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "conversion trigger failed: %s", esp_err_to_name(err));
            if (++consecutive_fail >= 3) {
                consecutive_fail = 0;
                ESP_LOGW(TAG, "1-Wire bus lost, re-enumerating");
                events_log(EVENT_WARNING, "1-Wire: bus lost, re-enumerating");
                wire_recover();
            }
            vTaskDelay(pdMS_TO_TICKS(DS18B20_CONVERSION_WAIT_MS));
            continue;
        }
        consecutive_fail = 0;

        /* Читать сразу после запуска нельзя: в 12-битном режиме
         * преобразование ещё идёт, мы получили бы результат прошлого цикла,
         * а частый повторный запуск не даёт ему завершиться.
         * Драйвер (ds18b20_trigger_temperature_conversion_for_all) уже
         * выдерживает 800 мс внутри, поэтому второй такой же паузы здесь нет:
         * иначе цикл растягивается до ~1.7 с и тренд °C/мин завышается. */
        WD_FEED("sensors");

        xSemaphoreTake(s_bus_mtx, portMAX_DELAY);
        {
            int64_t now = esp_timer_get_time();
            for (int i = 0; i < count; i++) {
                float t;
                if (ds18b20_get_temperature(devs[i], &t) != ESP_OK || t <= -100.0f) {
                    // Отказ датчика: окно фильтра не должно считаться
                    // достоверным, но глушить весь канал из-за одной
                    // ошибки тоже нельзя.
                    continue;
                }

                // Среднее по окну с игнорированием отказов; тренд и
                // предупреждение о росте — внутри temp_filter.
                float filtered = temp_filter_feed(i, t);

                const ds18b20_calib_t *c = &calibs[i];

                xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
                float diff = isfinite(filtered) ? (t - filtered) : 0.0f;
                noise_buf[i][noise_idx[i]] = diff;
                noise_idx[i] = (noise_idx[i] + 1) % NOISE_WIN;
                if (noise_fill[i] < NOISE_WIN) noise_fill[i]++;
                s_filtered[i]   = filtered;
                // Значение, отброшенное фильтром (диапазон/выброс), не
                // должно оставаться доступным через read_fast() как свежее.
                s_latest_cal[i] = isfinite(filtered)
                                      ? t * c->scale + c->offset
                                      : -127.0f;
                s_calibrated[i] = isfinite(filtered)
                                      ? filtered * c->scale + c->offset
                                      : -127.0f;
                if (isfinite(filtered)) {
                    s_update_us[i] = now;
                    s_have[i] = true;
                }
                xSemaphoreGive(s_cache_mtx);
            }
        }
        xSemaphoreGive(s_bus_mtx);

        WD_FEED("sensors");
        // Цикл ≈ 900 мс: ожидание преобразования 800 мс выше, здесь — пауза.
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

// ============================================================
esp_err_t hal_1wire_init(void) {
    s_bus_mtx = xSemaphoreCreateMutex();
    s_cache_mtx = xSemaphoreCreateMutex();
    if (!s_bus_mtx || !s_cache_mtx) {
        ESP_LOGE(TAG, "mutex allocation failed");
        return ESP_ERR_NO_MEM;
    }
    s_nvs_ok = (nvs_open("ds18b20", NVS_READWRITE, &nvs) == ESP_OK);

    temp_filter_module_init(MAX_SENSORS, FILTER_WINDOW);

    xSemaphoreTake(s_bus_mtx, portMAX_DELAY);
    esp_err_t err = wire_discover_locked();
    xSemaphoreGive(s_bus_mtx);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "1-Wire bus init failed: %s", esp_err_to_name(err));
    } else if (count > 0) {
        ESP_LOGI(TAG, "Found %d DS18B20 (12-bit)", count);
    } else {
        ESP_LOGW(TAG, "no DS18B20 sensors found");
    }

    // Задача запускается всегда: если шина/датчики появятся позже, она
    // найдёт их без перезагрузки (re-enumeration каждые 5 с).
    BaseType_t ok = xTaskCreatePinnedToCore(
        sensors_task, "sensors", 4096, NULL, 5, NULL, 1);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "failed to start sensor task");
        return ESP_ERR_NO_MEM;
    }
    return err;
}

int hal_1wire_count(void) { return count; }
int hal_1wire_online_count(void) { return s_online; }

bool hal_1wire_present(int idx) {
    return idx >= 0 && idx < count && rom_codes[idx][0] != 0;
}

const char* hal_1wire_addr_str(int idx) {
    return (idx >= 0 && idx < count) ? addr_strs[idx] : "?";
}

const uint8_t* hal_1wire_rom(int idx) {
    return (idx >= 0 && idx < count) ? rom_codes[idx] : NULL;
}

// ============================================================
float hal_1wire_read_raw(int idx) {
    if (idx < 0 || !s_bus_mtx) return -127.0f;
    xSemaphoreTake(s_bus_mtx, portMAX_DELAY);
    float t = -127.0f;
    // count/devs могли измениться во время re-enumeration: проверяем
    // индекс уже под мьютексом шины.
    if (idx < count && devs[idx] &&
        ds18b20_get_temperature(devs[idx], &t) != ESP_OK)
        t = -127.0f;
    xSemaphoreGive(s_bus_mtx);
    return t;
}

float hal_1wire_read_filtered(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return -127.0f;
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float v = cache_fresh(idx, now) ? s_filtered[idx] : -127.0f;
    xSemaphoreGive(s_cache_mtx);
    return v;
}

float hal_1wire_read_fast(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return -127.0f;
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float v = cache_fresh(idx, now) ? s_latest_cal[idx] : -127.0f;
    xSemaphoreGive(s_cache_mtx);
    return v;
}

int64_t hal_1wire_last_update_us(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return 0;
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    int64_t t = s_update_us[idx];
    xSemaphoreGive(s_cache_mtx);
    return t;
}

float hal_1wire_read(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return -127.0f;
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float v = cache_fresh(idx, now) ? s_calibrated[idx] : -127.0f;
    if (cache_fresh(idx, now)) {
        if (s_update_us[idx] != s_trust_us[idx]) {
            float zvals[MAX_SENSORS] = {0};
            int zids[MAX_SENSORS] = {0};
            int zn = 0;
            for (int j = 0; j < count && zn < MAX_SENSORS; j++) {
                if (cache_fresh(j, now) && s_calibrated[j] > -50.0f) {
                    zids[zn] = j;
                    zvals[zn] = s_calibrated[j];
                    zn++;
                }
            }
            zone_result_t zr = {0};
            zone_consensus(zvals, zids, zn, &zr);
            bool self_outlier = (zn >= 3) && ((zr.outlier_mask & (1u << idx)) != 0);

            float peers[MAX_SENSORS] = {0};
            int pn = 0;
            for (int j = 0; j < count && pn < MAX_SENSORS; j++) {
                if (j == idx || !cache_fresh(j, now) || s_calibrated[j] <= -50.0f)
                    continue;
                if (zn >= 3 && (zr.outlier_mask & (1u << j)))
                    continue;
                peers[pn++] = s_calibrated[j];
            }
            float score = sensor_trust_score(&s_trust[idx], v, now, peers, pn);
            /* Штраф за «выброс» по zone_consensus здесь НЕ применяем:
             * датчики стоят в разных зонах (куб/колонна/рубашка), и штатная
             * разница 15–25 °C между ними иначе превращается в отказ
             * исправного датчика и остановку процесса. Несогласованность
             * видна в /api/trust (outlier_mask), но не блокирует чтение. */
            (void)self_outlier;
            bool accepted = sensor_trust_accept(&s_trust[idx], score);
            trust_dashboard_push((uint8_t)idx, score, now);
            if (!accepted && s_trust_ok[idx]) {
                bus_event_t ev = { EV_MAJOR, "TRUST_DROP", (uint8_t)idx,
                                   self_outlier ? "sensor rejected by trust/consensus"
                                                : "sensor rejected by trust", now };
                event_bus_publish(&ev);
            }
            if (accepted) sensor_trust_mark_accepted(&s_trust[idx], v, now);
            s_trust_ok[idx] = accepted;
            s_trust_us[idx] = s_update_us[idx];
        }
        if (!s_trust_ok[idx]) {
            xSemaphoreGive(s_cache_mtx);
            return -127.0f;
        }

        if (!s_pipe_ready[idx]) {
            temp_pipeline_init(&s_pipe[idx], 0.01f, 0.1f);
            s_pipe_ready[idx] = true;
            s_pipe_source_us[idx] = 0;
        }
        if (s_update_us[idx] != s_pipe_source_us[idx]) {
            s_pipe_source_us[idx] = s_update_us[idx];
            float filtered = temp_pipeline_update(&s_pipe[idx], v, 1013.25f);
            s_pipe_out[idx] = isfinite(filtered) ? filtered : -127.0f;
        }
        v = s_pipe_out[idx];
    }
    xSemaphoreGive(s_cache_mtx);
    return v;
}

float hal_1wire_read_compensated(int idx, float pressure_hpa) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return -127.0f;
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float v = cache_fresh(idx, now) ? s_calibrated[idx] : -127.0f;
    if (cache_fresh(idx, now)) {
        if (!s_pipe_ready[idx]) {
            temp_pipeline_init(&s_pipe[idx], 0.01f, 0.1f);
            s_pipe_ready[idx] = true;
            s_pipe_source_us[idx] = 0;
        }
        if (s_update_us[idx] != s_pipe_source_us[idx]) {
            s_pipe_source_us[idx] = s_update_us[idx];
            float filtered = temp_pipeline_update(&s_pipe[idx], v, pressure_hpa);
            s_pipe_out[idx] = isfinite(filtered) ? filtered : -127.0f;
        }
        v = (s_pipe_out[idx] < -100.0f)
            ? -127.0f
            : temp_pipeline_compensate(&s_pipe[idx], pressure_hpa);
    }
    xSemaphoreGive(s_cache_mtx);
    return v;
}

float hal_1wire_trend(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return 0.0f;
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float trend = s_pipe_ready[idx] ? temp_pipeline_get_trend(&s_pipe[idx]) : 0.0f;
    xSemaphoreGive(s_cache_mtx);
    return trend;
}

int hal_1wire_read_all(float *out, int max) {
    int n = (count < max) ? count : max;
    for (int i = 0; i < n; i++) out[i] = hal_1wire_read(i);
    return n;
}

// ============================================================
// Упреждающий анализ: тренд фильтра канала 0 (куб) и 1 (колонна).
// ============================================================
bool hal_1wire_rising(int idx) {
    if (idx < 0 || idx >= count) return false;
    return temp_filter_ch_rising(idx);
}

float hal_1wire_slope(int idx) {
    if (idx < 0 || idx >= count) return 0.0f;
    return temp_filter_ch_slope(idx);
}

// ============================================================
const ds18b20_calib_t* hal_1wire_get_calib(int idx) {
    return (idx >= 0 && idx < count) ? &calibs[idx] : NULL;
}

void hal_1wire_set_calib(int idx, float offset, float scale) {
    if (idx < 0 || idx >= count) return;
    calibs[idx].offset = offset;
    calibs[idx].scale = scale;
    calibs[idx].calibrated = true;
    hal_1wire_save_calib();
    ESP_LOGI(TAG, "Calib[%d] %s: offset=%.3f scale=%.4f",
             idx, addr_strs[idx], offset, scale);
}

void hal_1wire_save_calib(void) {
    if (!s_nvs_ok) return;
    for (int i = 0; i < count; i++) {
        char key[16];
        calib_key(i, key, sizeof(key));
        nvs_set_blob(nvs, key, &calibs[i], sizeof(ds18b20_calib_t));
    }
    nvs_commit(nvs);
}

void hal_1wire_reset_calib(int idx) {
    if (idx < 0 || idx >= count) return;
    calibs[idx] = (ds18b20_calib_t){ .offset = 0, .scale = 1.0f, .calibrated = false };
    hal_1wire_save_calib();
    if (s_nvs_ok) {
        char legacy[16];
        snprintf(legacy, sizeof(legacy), "c%d", idx);
        nvs_erase_key(nvs, legacy);
        nvs_commit(nvs);
    }
}

float hal_1wire_noise_rms(int idx) {
    if (idx < 0 || idx >= count || !s_cache_mtx) return 0;
    xSemaphoreTake(s_cache_mtx, portMAX_DELAY);
    float sum2 = 0;
    int n = noise_fill[idx];
    for (int i = 0; i < n; i++) sum2 += noise_buf[idx][i] * noise_buf[idx][i];
    xSemaphoreGive(s_cache_mtx);
    return (n > 0) ? sqrtf(sum2 / (float)n) : 0;
}
