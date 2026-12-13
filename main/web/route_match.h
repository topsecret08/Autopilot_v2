#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// Сравнение зарегистрированного пути с request-target. esp_http_server кладёт
// в httpd_req_t.uri весь target строки запроса, включая query-строку
// ("/api/events?limit=50"), а таблица маршрутов хранит только путь. Поэтому
// путь сравниваем до '?', а query игнорируем.
//
// Чистая логика без esp_* зависимостей: тестируется в test/host.
static inline bool route_uri_match(const char *registered,
                                   const char *request_uri) {
    if (!registered || !request_uri) return false;
    size_t len = strcspn(request_uri, "?");
    return strlen(registered) == len && strncmp(registered, request_uri, len) == 0;
}
