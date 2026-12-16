#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CAPTIVE_DNS_MAX_PACKET 512

/*
 * Собирает ответ DNS на запрос `query`: на любой A-запрос отвечает адресом
 * `ip4` (точка доступа настройки), на остальные типы — пустым ответом.
 * Возвращает длину ответа или 0, если пакет не подходит для ответа.
 */
size_t captive_dns_build_reply(const uint8_t *query, size_t qlen,
                               uint8_t *out, size_t outcap,
                               const uint8_t ip4[4]);

/* Клиент находится в подсети точки доступа настройки 192.168.4.0/24. */
bool captive_dns_is_ap_client(const uint8_t addr[4]);
