#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Единая конфигурация автоматики. Все ключи хранятся в NVS namespace
// "automatika" (раньше часть лежала в отдельных namespace-ах).
//
// Ключи NVS:
//   api_key      строк(64)  REST API key, X-API-Key. Пусто = ключ не задан.
//   ctrl_mode    u8         control_mode_t: 0 PID, 1 PWM_BANG_BANG
//   out_dev      u8         output_device_t: 0 клапан, 1 насос-дозатор
//   hys          i32        гистерезис BANG_BANG, 0.01 °C (100 = 1.0 °C)
//   rate_mlmin   i32        скорость отбора, 0.01 мл/мин
//   flow_mlmin   i32        расход клапана при 100 %, 0.01 мл/мин
//   steps_per_ml u32        калибровка дозатора, шагов на мл
//   svc          u8         сервисный режим (диагностика исполнителей)

typedef enum {
    CONTROL_MODE_PID = 0,        // AutoPID → ШИМ/сигнал мощности
    CONTROL_MODE_PWM_BANG_BANG,  // двухпозиционный, порог HYS
    CONTROL_MODE_COUNT
} control_mode_t;

typedef enum {
    OUTPUT_DEVICE_VALVE = 0,     // клапан отбора (серво/соленоид)
    OUTPUT_DEVICE_PUMP,          // шаговый дозатор
    OUTPUT_DEVICE_COUNT
} output_device_t;

typedef enum {
    REGULATOR_NONE = 0,          // внутренний DAC/ШИМ
    REGULATOR_KVIC,              // внешний UART-регулятор
    REGULATOR_RMVK,              // внешний UART-регулятор
    REGULATOR_SEM_AVR,           // внешний UART-регулятор
    REGULATOR_SSR_PWM,           // внешний SSR/MOSFET по ШИМ
    REGULATOR_FINGLAI_SSVR,      // PWM -> аналог 0..5 В -> CONT/COM SSVR
    REGULATOR_COUNT
} regulator_type_t;

typedef enum {
    ANALOG_RANGE_0_5V = 0,
    ANALOG_RANGE_0_10V,
    ANALOG_RANGE_0_3V3,
    ANALOG_RANGE_COUNT
} analog_range_t;

typedef struct {
    regulator_type_t type;
    int16_t  pwm_gpio;        // -1 = не задан
    uint32_t pwm_freq_hz;     // 1..20000
    uint8_t  pwm_resolution;  // 1..14, по умолчанию 10
    bool     pwm_inverted;    // активный низкий вход
    uint32_t uart_baud;       // для UART-регуляторов
    analog_range_t analog_range;
    float    analog_min_pct;  // duty при 0 В, % (калибровка)
    float    analog_max_pct;  // duty при полной шкале, % (калибровка)
    bool     ssvr_power_sqrt; // процент = электрическая мощность (sqrt)
} regulator_settings_t;

#define API_KEY_LEN        33        // 32 hex + '\0'
#define API_KEY_NVS_NS     "automatika"
#define API_KEY_NVS_KEY    "api_key"
#define API_KEY_BOOTSTRAP_MARK "api_key_bootstrapped"

esp_err_t       control_config_init(void);
bool            control_config_ready(void);

control_mode_t  control_config_get_mode(void);
esp_err_t       control_config_set_mode(control_mode_t m);

output_device_t control_config_get_output_device(void);
esp_err_t       control_config_set_output_device(output_device_t d);

float           control_config_get_hys(void);
esp_err_t       control_config_set_hys(float hys);

float           control_config_get_rate_ml_min(void);
esp_err_t       control_config_set_rate_ml_min(float rate);
float           control_config_get_flow_ml_min(void);
esp_err_t       control_config_set_flow_ml_min(float flow);

uint32_t        control_config_get_steps_per_ml(void);
esp_err_t       control_config_set_steps_per_ml(uint32_t steps);

// --- Внешний регулятор мощности -------------------------------------
regulator_type_t control_config_get_regulator(void);
esp_err_t        control_config_set_regulator(regulator_type_t type);
uint32_t         control_config_get_regulator_baud(void);
esp_err_t        control_config_set_regulator_baud(uint32_t baud);
esp_err_t        control_config_get_regulator_settings(regulator_settings_t *out);
esp_err_t        control_config_set_regulator_settings(const regulator_settings_t *in);
const char      *control_config_regulator_name(regulator_type_t type);

// --- API key ---------------------------------------------------------
bool            control_config_api_has_key(void);
// Возвращает true, если ключ совпадает (сравнение за постоянное время).
bool            control_config_api_check(const char *key);
// Новый ключ (32 hex из esp_random) и сохранение в NVS.
esp_err_t       control_config_api_generate(char *out, size_t out_len);
// Пустой ключ: API закрыт полностью (любой запрос → 401).
esp_err_t       control_config_api_clear(void);
void            control_config_api_copy(char *out, size_t out_len);
// true после первой генерации ключа: повторный анонимный bootstrap запрещён.
bool            control_config_api_bootstrap_used(void);

// --- сервисный режим -------------------------------------------------
bool            control_config_service_enabled(void);
esp_err_t       control_config_set_service(bool on);

// --- Многоуровневый адаптивный PID ----------------------------------
bool            control_config_get_adaptive_pid(void);
esp_err_t       control_config_set_adaptive_pid(bool on);

// --- TSA (трубка связи с атмосферой) -------------------------------
// Порог температуры TSA: если TSA включён в hw_profile и температура >= порога,
// нагрев отключается (защита от отсутствия потока воды/охлаждения).
float           control_config_get_tsa_threshold_c(void);
esp_err_t       control_config_set_tsa_threshold_c(float c);

// --- Разгон ----------------------------------------------------------
// Мощность основного ТЭНа на разгоне и пороги отключения по температуре
// куба и колонны (первое достижение). Порог 0 — не проверять датчик.
float           control_config_get_boost_power_pct(void);
esp_err_t       control_config_set_boost_power_pct(float pct);
float           control_config_get_boost_stop_cube_c(void);
esp_err_t       control_config_set_boost_stop_cube_c(float c);
float           control_config_get_boost_stop_column_c(void);
esp_err_t       control_config_set_boost_stop_column_c(float c);

// --- HMI data service discovery (SD/HMI migration) -------------------
// Base URL for HMI TF data service (Wi-Fi HTTP primary). Empty = not configured.
#define HMI_DATA_SERVICE_BASE_URL_MAX 128
void            control_config_get_hmi_data_service_base_url(char *out, size_t out_len);
esp_err_t       control_config_set_hmi_data_service_base_url(const char *url);
bool            control_config_hmi_data_service_configured(void);
void            control_config_get_hmi_data_service_api_key(char *out, size_t out_len);
esp_err_t       control_config_set_hmi_data_service_api_key(const char *key);
bool            control_config_hmi_data_service_api_key_configured(void);
