#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define OTA_CHUNK_MAX 256

bool ota_chunk_size_ok(size_t len);
uint32_t ota_crc32(const void *data, size_t len);