#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "verify_config.h"

typedef float (*shadow_fn_t)(float setpoint, float sensor);

esp_err_t shadow_init(void);

// Неблокирующая передача события Event Bus в очередь shadow_wr.
bool shadow_log_event(const char *type, uint8_t priority, int64_t ts_us);

// Неблокирующая передача результата loop_verify в очередь shadow_wr.
bool shadow_log_loop(int64_t ts_ms, uint32_t aggregate, uint32_t flags,
                     uint32_t latency_us);

// Число диагностических записей, отброшенных из-за переполнения очереди.
uint32_t shadow_queue_dropped(void);

// Универсальная точка: возвращает только real_out, shadow пишется в лог.
float shadow_compute(const char *channel, float setpoint, float sensor,
                     float real_out, shadow_fn_t complex_fn);

// Тик для нагрева: читает setpoint/температуру из state и пишет теневой
// прогноз, не меняя реальный выход.
void shadow_tick_heater(float real_out);

// Запись теневого результата сложного PID (канал adaptive_pid).
void shadow_log_adaptive(const char *channel, float setpoint, float sensor,
                         float real_out, float shadow_out,
                         float kp, float ki, float kd);

// Простой предсказатель для тени и replay.
float shadow_pid_preview(float setpoint, float sensor);

// Ручной запуск / один шаг / отмена.
void shadow_request_run(void);
void shadow_request_step(void);
void shadow_cancel(void);

// Lifecycle API. Вызывать из обработчиков команд, не из периодического
// control loop: создание/завершение записи сеанса обращается к SQLite.
int64_t shadow_start_run(const char *mode);
esp_err_t shadow_finish_run(const char *metrics_json);
int64_t shadow_current_run(void);
