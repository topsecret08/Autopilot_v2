#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Разбор ответа HMI data service `GET /status`.
 *
 * Чистый C без зависимостей ESP-IDF: используется прошивкой контроллера
 * (web/web_api.c) и host-тестами. Контроллер не владеет данными — он лишь
 * публикует возможности сервиса HMI в GET /api/storage/status, поэтому
 * парсить нужно только флаги и счётчики, а не весь документ.
 */

typedef struct {
    bool parsed;                 // тело опознано как ответ hmi_data_service
    int  version;                // версия сервиса, 0 если поле отсутствует
    char status[16];             // "available" | "degraded" | ...
    bool hmi_sd_ready;
    bool file_read;
    bool file_write;
    bool manifest;
    bool logs;
    bool db_export;
    bool db_backup;
    bool bulk_transfer;
    bool bulk_import;
    bool write_enabled;
    bool auth_required;
    unsigned long free_kb;
    unsigned long total_kb;

    /* Заполняет проба контроллера, а не парсер ответа. */
    bool truncated;        /* тело обрезано буфером: часть флагов может быть false */
    int64_t probed_at_ms;  /* когда выполнялась проба, 0 — пробы не было */
} hmi_data_caps_t;

/* Заполняет out разобранными возможностями. Возвращает false, если тело не
 * является ответом hmi_data_service. len — длина тела без завершающего NUL;
 * буфер должен быть NUL-терминирован ровно на позиции len (так его заполняют
 * и HTTP-клиент, и host-тесты). */
bool hmi_data_caps_parse(const char *json, size_t len, hmi_data_caps_t *out);

/* Компактный JSON для discovery-блока /api/storage/status. Для неразобранного
 * ответа печатает {"probed":false}. now_ms — текущее время для age_ms. */
void hmi_data_caps_to_json(const hmi_data_caps_t *caps, int64_t now_ms,
                           char *buf, size_t max);
