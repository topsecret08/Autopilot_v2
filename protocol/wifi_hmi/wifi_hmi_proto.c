#include "wifi_hmi_proto.h"

#include <string.h>

static const char WIFI_HMI_MAGIC[4] = { 'A', 'W', 'H', '1' };

uint16_t wifi_hmi_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000u) crc = (uint16_t)((crc << 1) ^ 0x1021u);
            else crc <<= 1;
        }
    }
    return crc;
}

bool wifi_hmi_frame_encode(uint8_t *out, size_t *out_len,
                           const uint8_t *payload, size_t payload_len)
{
    if (!out || !out_len) return false;
    if (payload_len > WIFI_HMI_FRAME_MAX_PAYLOAD) return false;
    if (payload_len > 0 && !payload) return false;

    size_t total = WIFI_HMI_FRAME_MAGIC_LEN + payload_len + WIFI_HMI_FRAME_CRC_LEN;
    memcpy(out, WIFI_HMI_MAGIC, WIFI_HMI_FRAME_MAGIC_LEN);
    if (payload_len > 0) memcpy(out + WIFI_HMI_FRAME_MAGIC_LEN, payload, payload_len);
    uint16_t crc = wifi_hmi_crc16(payload, payload_len);
    out[WIFI_HMI_FRAME_MAGIC_LEN + payload_len] = (uint8_t)(crc & 0xFFu);
    out[WIFI_HMI_FRAME_MAGIC_LEN + payload_len + 1] = (uint8_t)((crc >> 8) & 0xFFu);
    *out_len = total;
    return true;
}

bool wifi_hmi_frame_decode(const uint8_t *data, size_t data_len,
                           uint8_t *payload_out, size_t *payload_len_out)
{
    if (!data || data_len < WIFI_HMI_FRAME_OVERHEAD) return false;
    if (memcmp(data, WIFI_HMI_MAGIC, WIFI_HMI_FRAME_MAGIC_LEN) != 0) return false;

    size_t payload_len = data_len - WIFI_HMI_FRAME_OVERHEAD;
    if (payload_len > WIFI_HMI_FRAME_MAX_PAYLOAD) return false;

    uint16_t crc_recv = (uint16_t)data[WIFI_HMI_FRAME_MAGIC_LEN + payload_len] |
                        ((uint16_t)data[WIFI_HMI_FRAME_MAGIC_LEN + payload_len + 1] << 8);
    uint16_t crc_calc = wifi_hmi_crc16(data + WIFI_HMI_FRAME_MAGIC_LEN, payload_len);
    if (crc_calc != crc_recv) return false;

    if (payload_out) memcpy(payload_out, data + WIFI_HMI_FRAME_MAGIC_LEN, payload_len);
    if (payload_len_out) *payload_len_out = payload_len;
    return true;
}

void wifi_hmi_parser_init(wifi_hmi_parser_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->state = WIFI_HMI_PARSER_IDLE;
}

void wifi_hmi_parser_reset(wifi_hmi_parser_t *p)
{
    wifi_hmi_parser_init(p);
}

size_t wifi_hmi_parser_feed_all(wifi_hmi_parser_t *p, const uint8_t *data, size_t len,
                                wifi_hmi_frame_cb_t cb, void *ctx)
{
    if (!p || !data) return 0;
    size_t completed = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        switch (p->state) {
        case WIFI_HMI_PARSER_IDLE:
        case WIFI_HMI_PARSER_MAGIC:
            if (b == (uint8_t)WIFI_HMI_MAGIC[p->magic_pos]) {
                p->magic_pos++;
                p->state = WIFI_HMI_PARSER_MAGIC;
                if (p->magic_pos == WIFI_HMI_FRAME_MAGIC_LEN) {
                    p->magic_pos = 0;
                    p->payload_received = 0;
                    p->state = WIFI_HMI_PARSER_PAYLOAD;
                }
            } else {
                if (b == (uint8_t)WIFI_HMI_MAGIC[0]) {
                    p->magic_pos = 1;
                    p->state = WIFI_HMI_PARSER_MAGIC;
                } else {
                    p->magic_pos = 0;
                    p->state = WIFI_HMI_PARSER_IDLE;
                }
            }
            break;
        case WIFI_HMI_PARSER_PAYLOAD:
            if (p->payload_received >= WIFI_HMI_FRAME_MAX_PAYLOAD + 2) {
                wifi_hmi_parser_init(p);
                i--;
                break;
            }
            p->payload[p->payload_received++] = b;
            if (p->payload_received >= 2) {
                size_t total = p->payload_received;
                size_t plen = total - 2;
                if (plen <= WIFI_HMI_FRAME_MAX_PAYLOAD) {
                    uint16_t crc_recv = (uint16_t)p->payload[plen] |
                                       ((uint16_t)p->payload[plen + 1] << 8);
                    uint16_t crc_calc = wifi_hmi_crc16(p->payload, plen);
                    if (crc_calc == crc_recv) {
                        p->payload_len = (uint16_t)plen;
                        p->state = WIFI_HMI_PARSER_DONE;
                        completed++;
                        /* reset for next frame, keep payload buffer for caller */
                        p->magic_pos = 0;
                        p->payload_received = 0;
                        p->state = WIFI_HMI_PARSER_IDLE;
                        if (cb) cb(p->payload, plen, ctx);
                    }
                }
            }
            break;
        default:
            wifi_hmi_parser_init(p);
            break;
        }
    }
    return completed;
}

int wifi_hmi_parser_feed(wifi_hmi_parser_t *p, const uint8_t *data, size_t len)
{
    return (int)wifi_hmi_parser_feed_all(p, data, len, NULL, NULL);
}
