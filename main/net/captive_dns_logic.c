#include "captive_dns_logic.h"

#include <string.h>

#define DNS_HEADER_LEN 12
#define DNS_TYPE_A     1
#define DNS_ANSWER_TTL 60

size_t captive_dns_build_reply(const uint8_t *q, size_t qlen,
                               uint8_t *out, size_t outcap,
                               const uint8_t ip4[4])
{
    if (!q || !out || !ip4 || qlen < DNS_HEADER_LEN || qlen > CAPTIVE_DNS_MAX_PACKET) {
        return 0;
    }
    if (q[2] & 0x80) {          /* это уже ответ, не отвечаем на ответы */
        return 0;
    }
    if (((uint16_t)q[4] << 8 | q[5]) < 1) {
        return 0;
    }

    size_t off = DNS_HEADER_LEN;
    for (;;) {
        if (off >= qlen) return 0;
        uint8_t label = q[off];
        if (label == 0) {
            off += 1;
            break;
        }
        if (label & 0xC0) return 0;     /* сжатие в вопросе не допускаем */
        if (label > 63) return 0;
        off += 1 + (size_t)label;
        if (off > qlen) return 0;
    }
    if (off + 4 > qlen) return 0;

    uint16_t qtype = (uint16_t)((q[off] << 8) | q[off + 1]);
    size_t question_end = off + 4;
    size_t answer_len = (qtype == DNS_TYPE_A) ? 16 : 0;
    size_t total = question_end + answer_len;
    if (total > outcap) return 0;

    memcpy(out, q, 2);                   /* ID запроса */
    out[2] = 0x84;                       /* QR=1, AA=1 */
    out[3] = 0x00;                       /* RCODE=0 */
    out[4] = 0x00;
    out[5] = 0x01;                       /* QDCOUNT=1 */
    out[6] = 0x00;
    out[7] = answer_len ? 0x01 : 0x00;   /* ANCOUNT */
    out[8] = out[9] = out[10] = out[11] = 0x00;
    memcpy(out + DNS_HEADER_LEN, q + DNS_HEADER_LEN, question_end - DNS_HEADER_LEN);

    if (answer_len) {
        uint8_t *a = out + question_end;
        a[0] = 0xC0; a[1] = 0x0C;        /* имя — указатель на вопрос */
        a[2] = 0x00; a[3] = DNS_TYPE_A;
        a[4] = 0x00; a[5] = 0x01;        /* класс IN */
        a[6] = 0x00; a[7] = 0x00;
        a[8] = 0x00; a[9] = DNS_ANSWER_TTL;
        a[10] = 0x00; a[11] = 0x04;      /* RDLENGTH */
        a[12] = ip4[0]; a[13] = ip4[1]; a[14] = ip4[2]; a[15] = ip4[3];
    }
    return total;
}

bool captive_dns_is_ap_client(const uint8_t addr[4])
{
    return addr && addr[0] == 192 && addr[1] == 168 && addr[2] == 4;
}
