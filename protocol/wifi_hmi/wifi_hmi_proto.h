#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Reserve Wi-Fi channel protocol between Autopilot controller and HMI panel.
 * Transport: TCP, controller listens on port 3333, HMI connects as client
 * (default 192.168.4.1:3333). Used as fallback when CAN is unavailable and
 * for single-frame recipe/params transfer up to 2047 bytes.
 *
 * Frame format (AWH2): magic "AWH2" + payload_len (u16 LE) +
 * payload (<= 2047 bytes) + CRC16 (CCITT-FALSE) over payload.
 * Decode/parser also accepts the legacy "AWH1" frame (magic + payload + CRC)
 * while both boards are updated. New frames always use AWH2.
 * All multi-byte fields are little-endian.
 */

#define WIFI_HMI_TCP_PORT           3333u
#define WIFI_HMI_DEFAULT_HOST       "192.168.4.1"
#define WIFI_HMI_FRAME_MAGIC        "AWH2"
#define WIFI_HMI_FRAME_MAGIC_V1     "AWH1"
#define WIFI_HMI_FRAME_MAGIC_LEN    4u
#define WIFI_HMI_FRAME_LEN_LEN      2u
#define WIFI_HMI_FRAME_MAX_PAYLOAD  2047u
#define WIFI_HMI_FRAME_CRC_LEN      2u
#define WIFI_HMI_FRAME_HEADER_LEN   (WIFI_HMI_FRAME_MAGIC_LEN + WIFI_HMI_FRAME_LEN_LEN)
#define WIFI_HMI_FRAME_OVERHEAD     (WIFI_HMI_FRAME_HEADER_LEN + WIFI_HMI_FRAME_CRC_LEN)
#define WIFI_HMI_CAN_FALLBACK_MS    800u

#define WIFI_HMI_CHANNEL_CAN        0u
#define WIFI_HMI_CHANNEL_WIFI       1u

/*
 * Payload multiplexing. Untagged payloads keep their legacy meaning: an
 * 8-byte CAN command/ACK frame, "PING"/"PONG", "RCP1..." or "OTA1...".
 * The tagged forms let both links work at the same time (CAN or Wi-Fi, or
 * both): a CAN failure does not blank the panel and a Wi-Fi drop does not
 * disturb CAN.
 *
 *   HMI -> controller poll : { WIFI_HMI_TAG_POLL, seq }        (2 bytes)
 *   HMI -> controller logs : { WIFI_HMI_TAG_LOG_POLL, seq, acked }  (3 bytes)
 *   controller -> HMI frame: { WIFI_HMI_TAG_CAN, id_lo, id_hi, data[8] }
 *                            (11 bytes, id = CAN identifier)
 */
#define WIFI_HMI_TAG_CAN            0xA5u
#define WIFI_HMI_TAG_POLL           0x51u
#define WIFI_HMI_TAG_LOG_POLL       0x52u
/* Result of a multi-frame operation sent over the reserve link:
 * { WIFI_HMI_TAG_RESULT, op, status, detail, value[4] LE } (8 bytes).
 * op: 1 recipe, 2 OTA chunk. status: 0 failed, 1 ok.
 * recipe: detail = CAN_HMI_ERR_*, value = apply status.
 * OTA:    detail = 0, value = bytes written acknowledged by controller. */
#define WIFI_HMI_TAG_RESULT         0x53u
#define WIFI_HMI_RESULT_LEN         8u
#define WIFI_HMI_RESULT_RECIPE      1u
#define WIFI_HMI_RESULT_OTA         2u
#define WIFI_HMI_TAGGED_FRAME_LEN   11u
#define WIFI_HMI_POLL_LEN           2u
#define WIFI_HMI_LOG_POLL_LEN       3u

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
    uint8_t  version;
    uint8_t  len_pos;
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
/* Feed bytes and hand every complete frame to cb. Use this one for a TCP
 * stream: a single recv() can carry several back-to-back frames, which
 * wifi_hmi_parser_feed() cannot report (it only keeps the last payload).
 * Returns the number of frames delivered. */
typedef void (*wifi_hmi_frame_cb_t)(const uint8_t *payload, size_t payload_len, void *ctx);
size_t wifi_hmi_parser_feed_all(wifi_hmi_parser_t *p, const uint8_t *data, size_t len,
                                wifi_hmi_frame_cb_t cb, void *ctx);
void wifi_hmi_parser_reset(wifi_hmi_parser_t *p);

/* Aliases for compatibility */
#define awh1_crc16                  wifi_hmi_crc16
#define awh1_frame_encode           wifi_hmi_frame_encode
#define awh1_frame_decode           wifi_hmi_frame_decode
#define awh1_parser_init            wifi_hmi_parser_init
#define awh1_parser_feed            wifi_hmi_parser_feed
#define awh1_parser_feed_all        wifi_hmi_parser_feed_all
#define awh1_parser_reset           wifi_hmi_parser_reset
#define AWH1_FRAME_MAGIC            WIFI_HMI_FRAME_MAGIC
#define AWH1_MAX_PAYLOAD            WIFI_HMI_FRAME_MAX_PAYLOAD