#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * Интерфейс CAN (TWAI) ведомого для внешней HMI-панели.
 * В прикладном протоколе ведущая — HMI: она опрашивает и посылает команды,
 * контроллер отвечает. Логика безопасности и E-STOP остаются на контроллере.
 */
esp_err_t can_hmi_init(void);
bool can_hmi_test_busy(void);
bool can_hmi_ready(void);
uint32_t can_hmi_last_cmd_age_ms(void);

/* Резервный Wi-Fi канал: кадр команды/ACK в формате CAN (8 байт). */
void can_hmi_handle_wifi_frame(const uint8_t *payload, size_t len);
void can_hmi_handle_wifi_recipe(const uint8_t *payload, size_t len);
void can_hmi_handle_wifi_ota(const uint8_t *payload, size_t len);
