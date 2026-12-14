#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Резервный Wi-Fi канал: контроллер — TCP-сервер на порту 3333,
// HMI — клиент (по умолчанию 192.168.4.1:3333). Кадры: "AWH1" + payload + CRC16.
// Канал работает параллельно с CAN: телеметрия уходит в оба канала, поэтому
// обрыв CAN не ломает связь при живом Wi-Fi и наоборот.

esp_err_t wifi_reserve_server_start(void);
void      wifi_reserve_server_stop(void);
bool      wifi_reserve_server_running(void);

// Отправить один кадр (payload) подключённому HMI. Возвращает ESP_OK при успехе.
esp_err_t wifi_reserve_send(const uint8_t *payload, size_t payload_len);

// true, если HMI сейчас подключена по Wi-Fi (можно слать телеметрию).
bool      wifi_reserve_client_connected(void);

// Зарегистрировать обработчик входящих кадров (payload).
typedef void (*wifi_reserve_rx_cb_t)(const uint8_t *payload, size_t payload_len);
void wifi_reserve_set_rx_callback(wifi_reserve_rx_cb_t cb);

// ??????????? ??????? ????? ????????? ?????? (????), -1 ???? ?? ????????.
int       wifi_reserve_stack_min_bytes(void);