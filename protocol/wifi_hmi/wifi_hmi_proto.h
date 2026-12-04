#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Reserve Wi-Fi channel protocol between Automatika controller and HMI panel.
 * Transport: TCP, controller listens on port 3333, HMI connects as client
 * (default 192.168.4.1:3333). Used as fallback when CAN is unavailable and
 * for single-frame recipe/params transfer up to 2047 bytes.
 *
 * Frame format: magic "AWH1" + payload (<= 2047 bytes) + CRC16 (CCITT-FALSE).
 * All multi-byte fields are little-endian.
 */

#define WIFI_HMI_TCP_PORT           3333u
#define WIFI_HMI_DEFAULT_HOST       "192.168.4.1"
#define WIFI_HMI_FRAME_MAGIC        "AWH1"
#define WIFI_HMI_FRAME_MAGIC_LEN    4u
#define WIFI_HMI_FRAME_MAX_PAYLOAD  2047u
#define WIFI_HMI_FRAME_CRC_LEN      2u
#define WIFI_HMI_FRAME_OVERHEAD     (WIFI_HMI_FRAME_MAGIC_LEN + WIFI_HMI_FRAME_CRC_LEN)
#define WIFI_HMI_CAN_FALLBACK_MS    800u

#define WIFI_HMI_CHANNEL_CAN        0u
#define WIFI_HMI_CHANNEL_WIFI       1u

/* Streaming parser states */
#define WIFI_HMI_PARSER_IDLE        0
#define WIFI_HMI_PARSER_MAGIC       1
#define WIFI_HMI_PARSER_PAYLOAD     2
#define WIFI_HMI_PARSER_CRC         3
#define WIFI_HMI_PARSER_DONE        4
#define WIFI_HMI_PARSER_ERROR       5

typedef struct {
    uint8_t  state;
    uint8_t  magic_pos;
    uint16_t payload_len;
    uint16_t payload_received;
    uint8_t  payload[WIFI_HMI_FRAME_MAX_PAYLOAD];
    uint8_t  crc_buf[2];
    uint8_t  crc_pos;
    uint16_t crc_calc;
    uint16_t crc_recv;
} wifi_hmi_parser_t;

/* CRC-16/CCITT-FALSE (shared with CAN protocol) */
uint16_t wifi_hmi_crc16(const uint8_t *data, size_t len);

/* Encode a payload into a complete frame. Returns true on success. */
bool wifi_hmi_frame_encode(uint8_t *out, size_t *out_len,
                           const uint8_t *payload, size_t payload_len);

/* Decode a complete frame. Returns true if valid (magic + crc). */
bool wifi_hmi_frame_decode(const uint8_t *data, size_t data_len,
                           uint8_t *payload_out, size_t *payload_len_out);

/* Streaming parser API */
void wifi_hmi_parser_init(wifi_hmi_parser_t *p);
/* Feed bytes; returns 1 when a complete valid frame is available in p->payload. */
int  wifi_hmi_parser_feed(wifi_hmi_parser_t *p, const uint8_t *data, size_t len);
void wifi_hmi_parser_reset(wifi_hmi_parser_t *p);

/* Aliases for compatibility */
#define awh1_crc16                  wifi_hmi_crc16
#define awh1_frame_encode           wifi_hmi_frame_encode
#define awh1_frame_decode           wifi_hmi_frame_decode
#define awh1_parser_init            wifi_hmi_parser_init
#define awh1_parser_feed            wifi_hmi_parser_feed
#define awh1_parser_reset           wifi_hmi_parser_reset
#define AWH1_FRAME_MAGIC            WIFI_HMI_FRAME_MAGIC
#define AWH1_MAX_PAYLOAD            WIFI_HMI_FRAME_MAX_PAYLOAD