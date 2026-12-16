#include "captive_dns_logic.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

/* Запрос: id 0x1234, RD=1, QDCOUNT=1, имя example.com, тип qtype, класс IN. */
static size_t make_query(uint8_t *buf, uint16_t qtype)
{
    static const uint8_t head[] = {
        0x12, 0x34, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0,
    };
    memcpy(buf, head, sizeof(head));
    size_t n = sizeof(head);
    buf[n++] = (uint8_t)(qtype >> 8);
    buf[n++] = (uint8_t)(qtype & 0xFF);
    buf[n++] = 0x00;
    buf[n++] = 0x01;
    return n;
}

static void test_a_query_answered_with_ap_ip(void)
{
    uint8_t q[CAPTIVE_DNS_MAX_PACKET], r[CAPTIVE_DNS_MAX_PACKET];
    const uint8_t ip[4] = {192, 168, 4, 1};
    size_t qlen = make_query(q, 1);
    size_t rlen = captive_dns_build_reply(q, qlen, r, sizeof(r), ip);

    CHECK(rlen == qlen + 16);
    CHECK(r[0] == 0x12 && r[1] == 0x34);          /* ID сохранён */
    CHECK(r[2] == 0x84 && r[3] == 0x00);          /* ответ, без ошибки */
    CHECK(r[4] == 0x00 && r[5] == 0x01);          /* QDCOUNT=1 */
    CHECK(r[6] == 0x00 && r[7] == 0x01);          /* ANCOUNT=1 */
    CHECK(memcmp(r + 12, q + 12, qlen - 12) == 0); /* вопрос повторён */
    CHECK(r[qlen] == 0xC0 && r[qlen + 1] == 0x0C); /* имя — указатель */
    CHECK(r[qlen + 2] == 0x00 && r[qlen + 3] == 0x01); /* тип A */
    CHECK(r[qlen + 10] == 0x00 && r[qlen + 11] == 0x04); /* RDLENGTH */
    CHECK(r[qlen + 12] == 192 && r[qlen + 13] == 168);
    CHECK(r[qlen + 14] == 4 && r[qlen + 15] == 1);
}

static void test_non_a_query_gets_empty_answer(void)
{
    uint8_t q[CAPTIVE_DNS_MAX_PACKET], r[CAPTIVE_DNS_MAX_PACKET];
    const uint8_t ip[4] = {192, 168, 4, 1};
    size_t qlen = make_query(q, 28);              /* AAAA */
    size_t rlen = captive_dns_build_reply(q, qlen, r, sizeof(r), ip);

    CHECK(rlen == qlen);
    CHECK(r[7] == 0x00);                          /* ANCOUNT=0 */
    CHECK(r[2] == 0x84);
}

static void test_invalid_packets_rejected(void)
{
    uint8_t q[CAPTIVE_DNS_MAX_PACKET], r[CAPTIVE_DNS_MAX_PACKET];
    const uint8_t ip[4] = {192, 168, 4, 1};
    size_t qlen = make_query(q, 1);

    CHECK(captive_dns_build_reply(q, 11, r, sizeof(r), ip) == 0);       /* короче заголовка */
    CHECK(captive_dns_build_reply(q, qlen - 3, r, sizeof(r), ip) == 0); /* обрезан вопрос */
    CHECK(captive_dns_build_reply(NULL, qlen, r, sizeof(r), ip) == 0);
    CHECK(captive_dns_build_reply(q, qlen, NULL, sizeof(r), ip) == 0);
    CHECK(captive_dns_build_reply(q, qlen, r, sizeof(r), NULL) == 0);
    CHECK(captive_dns_build_reply(q, qlen, r, qlen + 15, ip) == 0);     /* мало места под ответ */

    uint8_t resp[CAPTIVE_DNS_MAX_PACKET];
    memcpy(resp, q, qlen);
    resp[2] |= 0x80;                              /* QR=1: это уже ответ */
    CHECK(captive_dns_build_reply(resp, qlen, r, sizeof(r), ip) == 0);

    uint8_t zero_qd[CAPTIVE_DNS_MAX_PACKET];
    memcpy(zero_qd, q, qlen);
    zero_qd[5] = 0x00;                            /* QDCOUNT=0 */
    CHECK(captive_dns_build_reply(zero_qd, qlen, r, sizeof(r), ip) == 0);

    uint8_t compressed[CAPTIVE_DNS_MAX_PACKET];
    memcpy(compressed, q, qlen);
    compressed[12] = 0xC0;                        /* указатель в вопросе */
    CHECK(captive_dns_build_reply(compressed, qlen, r, sizeof(r), ip) == 0);

    uint8_t long_label[CAPTIVE_DNS_MAX_PACKET];
    memcpy(long_label, q, qlen);
    long_label[12] = 64;                          /* метка длиннее 63 байт */
    CHECK(captive_dns_build_reply(long_label, qlen, r, sizeof(r), ip) == 0);
}

static void test_ap_client_filter(void)
{
    const uint8_t ap[4] = {192, 168, 4, 2};
    const uint8_t home[4] = {192, 168, 1, 145};
    const uint8_t other[4] = {10, 0, 0, 5};
    CHECK(captive_dns_is_ap_client(ap));
    CHECK(!captive_dns_is_ap_client(home));
    CHECK(!captive_dns_is_ap_client(other));
    CHECK(!captive_dns_is_ap_client(NULL));
}

int main(void)
{
    test_a_query_answered_with_ap_ip();
    test_non_a_query_gets_empty_answer();
    test_invalid_packets_rejected();
    test_ap_client_filter();
    if (failures) {
        fprintf(stderr, "captive dns: %d failure(s)\n", failures);
        return 1;
    }
    printf("captive dns: OK\n");
    return 0;
}
