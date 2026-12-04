#include "ota_chunk_logic.h"

#include <stddef.h>

bool ota_chunk_size_ok(size_t len)
{
    return len > 0 && len <= OTA_CHUNK_MAX;
}

/* Standard CRC-32 (zlib) */
uint32_t ota_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) {
            if (crc & 1u) crc = (crc >> 1) ^ 0xEDB88320u;
            else crc >>= 1;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}