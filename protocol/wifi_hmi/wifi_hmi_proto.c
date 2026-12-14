#include "wifi_hmi_proto.h"

#include <string.h>

static const char WIFI_HMI_MAGIC_V2[4] = { 'A', 'W', 'H', '2' };
static const char WIFI_HMI_MAGIC_V1[4] = { 'A', 'W', 'H', '1' };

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

    size_t total = WIFI_HMI_FRAME_OVERHEAD + payload_len;
    memcpy(out, WIFI_HMI_MAGIC_V2, WIFI_HMI_FRAME_MAGIC_LEN);
    out[4] = (uint8_t)(payload_len & 0xFFu);
    out[5] = (uint8_t)((payload_len >> 8) & 0xFFu);
    if (payload_len > 0) memcpy(out + WIFI_HMI_FRAME_HEADER_LEN, payload, payload_len);
    uint16_t crc = wifi_hmi_crc16(payload, payload_len);
    size_t crc_pos = WIFI_HMI_FRAME_HEADER_LEN + payload_len;
    out[crc_pos] = (uint8_t)(crc & 0xFFu);
    out[crc_pos + 1] = (uint8_t)((crc >> 8) & 0xFFu);
    *out_len = total;
    return true;
}

static bool frame_v1(const uint8_t *data, size_t data_len,
                     uint8_t *payload_out, size_t *payload_len_out)
{
    if (data_len < 4 + 2) return false;
    size_t payload_len = data_len - (4 + 2);
    if (payload_len > WIFI_HMI_FRAME_MAX_PAYLOAD) return false;
    uint16_t crc_recv = (uint16_t)data[4 + payload_len] |
                        ((uint16_t)data[4 + payload_len + 1] << 8);
    if (wifi_hmi_crc16(data + 4, payload_len) != crc_recv) return false;
    if (payload_out) memcpy(payload_out, data + 4, payload_len);
    if (payload_len_out) *payload_len_out = payload_len;
    return true;
}

bool wifi_hmi_frame_decode(const uint8_t *data, size_t data_len,
                           uint8_t *payload_out, size_t *payload_len_out)
{
    if (!data) return false;
    if (data_len >= 4 && memcmp(data, WIFI_HMI_MAGIC_V1, 4) == 0)
        return frame_v1(data, data_len, payload_out, payload_len_out);
    if (data_len < WIFI_HMI_FRAME_OVERHEAD ||
        memcmp(data, WIFI_HMI_MAGIC_V2, 4) != 0) return false;
    size_t payload_len = (size_t)data[4] | ((size_t)data[5] << 8);
    if (payload_len > WIFI_HMI_FRAME_MAX_PAYLOAD ||
        data_len != WIFI_HMI_FRAME_OVERHEAD + payload_len) return false;
    uint16_t crc_recv = (uint16_t)data[WIFI_HMI_FRAME_HEADER_LEN + payload_len] |
                        ((uint16_t)data[WIFI_HMI_FRAME_HEADER_LEN + payload_len + 1] << 8);
    if (wifi_hmi_crc16(data + WIFI_HMI_FRAME_HEADER_LEN, payload_len) != crc_recv)
        return false;
    if (payload_out) memcpy(payload_out, data + WIFI_HMI_FRAME_HEADER_LEN, payload_len);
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

/* Legacy AWH1 has no length field: consume payload+CRC and emit a frame at the
 * first prefix whose trailing two bytes match CRC. Kept only for rolling
 * upgrades; it is bounded by WIFI_HMI_FRAME_MAX_PAYLOAD. */
static size_t feed_legacy(wifi_hmi_parser_t *p, const uint8_t *data, size_t len,
                          wifi_hmi_frame_cb_t cb, void *ctx)
{
    size_t completed = 0;
    for (size_t i = 0; i < len; i++) {
        if (p->payload_received >= WIFI_HMI_FRAME_MAX_PAYLOAD + 2) {
            wifi_hmi_parser_init(p);
            /* reprocess current byte as possible magic start */
            if (data[i] == 'A') { p->magic_pos = 1; p->state = WIFI_HMI_PARSER_MAGIC; }
            continue;
        }
        p->payload[p->payload_received++] = data[i];
        if (p->payload_received >= 2) {
            size_t total = p->payload_received;
            size_t plen = total - 2;
            if (plen <= WIFI_HMI_FRAME_MAX_PAYLOAD) {
                uint16_t crc_recv = (uint16_t)p->payload[plen] |
                                    ((uint16_t)p->payload[plen + 1] << 8);
                if (wifi_hmi_crc16(p->payload, plen) == crc_recv) {
                    p->payload_len = (uint16_t)plen;
                    completed++;
                    if (cb) cb(p->payload, plen, ctx);
                    p->magic_pos = 0;
                    p->payload_received = 0;
                    p->state = WIFI_HMI_PARSER_IDLE;
                    p->payload_len = (uint16_t)plen;
                }
            }
        }
    }
    return completed;
}

size_t wifi_hmi_parser_feed_all(wifi_hmi_parser_t *p, const uint8_t *data, size_t len,
                                wifi_hmi_frame_cb_t cb, void *ctx)
{
    if (!p || !data) return 0;
    size_t completed = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        if (p->state == WIFI_HMI_PARSER_PAYLOAD && p->version == 1)
            return completed + feed_legacy(p, data + i, len - i, cb, ctx);

        switch (p->state) {
        case WIFI_HMI_PARSER_IDLE:
        case WIFI_HMI_PARSER_MAGIC:
            if (p->magic_pos < WIFI_HMI_FRAME_MAGIC_LEN &&
                b == (uint8_t)WIFI_HMI_MAGIC_V2[p->magic_pos]) {
                p->magic_pos++;
                p->version = 2;
                p->state = WIFI_HMI_PARSER_MAGIC;
                if (p->magic_pos == WIFI_HMI_FRAME_MAGIC_LEN) {
                    p->magic_pos = 0;
                    p->len_pos = 0;
                    p->payload_len = 0;
                    p->payload_received = 0;
                    p->state = WIFI_HMI_PARSER_PAYLOAD;
                }
            } else if (p->magic_pos < 4 &&
                       b == (uint8_t)WIFI_HMI_MAGIC_V1[p->magic_pos]) {
                p->magic_pos++;
                p->version = 1;
                p->state = WIFI_HMI_PARSER_MAGIC;
                if (p->magic_pos == 4) {
                    p->magic_pos = 0;
                    p->payload_received = 0;
                    p->version = 1;
                    p->state = WIFI_HMI_PARSER_PAYLOAD;
                }
            } else if (b == 'A') {
                /* Restart on overlapping magic prefix. */
                p->magic_pos = 1;
                p->version = 0;
                p->state = WIFI_HMI_PARSER_MAGIC;
            } else {
                p->magic_pos = 0;
                p->version = 0;
                p->state = WIFI_HMI_PARSER_IDLE;
            }
            break;
        case WIFI_HMI_PARSER_PAYLOAD:
            if (p->version == 1) {
                /* feed_legacy handles the rest of the buffer. */
                completed += feed_legacy(p, data + i, len - i, cb, ctx);
                return completed;
            }
            if (p->len_pos < 2) {
                if (p->len_pos == 0) p->payload_len = b;
                else p->payload_len |= (uint16_t)b << 8;
                p->len_pos++;
                if (p->payload_len > WIFI_HMI_FRAME_MAX_PAYLOAD) {
                    wifi_hmi_parser_init(p);
                }
                break;
            }
            if (p->payload_received < p->payload_len) {
                p->payload[p->payload_received++] = b;
                break;
            }
            if (p->crc_pos == 0) {
                p->crc_buf[0] = b;
                p->crc_pos = 1;
                break;
            }
            p->crc_buf[1] = b;
            p->crc_recv = (uint16_t)p->crc_buf[0] | ((uint16_t)p->crc_buf[1] << 8);
            if (wifi_hmi_crc16(p->payload, p->payload_len) == p->crc_recv) {
                uint16_t flen = p->payload_len;
                completed++;
                if (cb) cb(p->payload, flen, ctx);
                wifi_hmi_parser_init(p);
                p->payload_len = flen;
            } else {
                wifi_hmi_parser_init(p);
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
