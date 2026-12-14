#include "web_push.h"

#include "api_auth.h"
#include "rate_limit.h"
#include "config.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_crt_bundle.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "mbedtls/base64.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/mem_attr.h"

#define TAG "WEB_PUSH"
#define NS "pushcfg"
#define MAX_SUBS 4
#define MAX_EP 256
#define MAX_KEY 128
#define MAX_AUTH 64

typedef struct {
    char endpoint[MAX_EP];
    char p256dh[MAX_KEY];
    char auth[MAX_AUTH];
} sub_t;

typedef struct {
    char title[48];
    char body[160];
    bool critical;
} push_msg_t;

static mbedtls_ecp_keypair s_key;
static char s_pub_b64[128];
static LARGE_BSS_ATTR sub_t s_subs[MAX_SUBS];
static int s_sub_count = 0;
static bool s_ready = false;
static SemaphoreHandle_t s_mtx = NULL;
static QueueHandle_t s_q = NULL;
static TaskHandle_t s_task = NULL;

static void web_push_task(void *arg);

static void b64url_encode(const unsigned char *in, size_t inlen, char *out, size_t outsz) {
    size_t olen = 0;
    mbedtls_base64_encode((unsigned char *)out, outsz, &olen, in, inlen);
    out[olen] = '\0';
    for (char *p = out; *p; p++) {
        if (*p == '+') *p = '-';
        else if (*p == '/') *p = '_';
        else if (*p == '=') { *p = '\0'; break; }
    }
}

static int rng_cb(void *ctx, unsigned char *buf, size_t len) {
    (void)ctx;
    for (size_t i = 0; i < len; i++) buf[i] = (unsigned char)esp_random();
    return 0;
}

static esp_err_t load_or_gen_keys(void) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return ESP_FAIL;
    size_t priv_len = 32, pub_len = 65;
    unsigned char priv[32], pub[65];
    esp_err_t err = nvs_get_blob(h, "vapid_priv", priv, &priv_len);
    if (err == ESP_OK) {
        err = nvs_get_blob(h, "vapid_pub", pub, &pub_len);
    }
    if (err != ESP_OK) {
        mbedtls_ecp_keypair_init(&s_key);
        int rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, &s_key, rng_cb, NULL);
        if (rc != 0) { nvs_close(h); return ESP_FAIL; }
        /* export private D */
        size_t dlen = mbedtls_mpi_size(&s_key.MBEDTLS_PRIVATE(d));
        if (dlen > 32) dlen = 32;
        memset(priv, 0, 32);
        mbedtls_mpi_write_binary(&s_key.MBEDTLS_PRIVATE(d), priv + (32 - dlen), dlen);
        /* export public point uncompressed */
        pub[0] = 0x04;
        size_t plen = 32;
        mbedtls_mpi_write_binary(&s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(X), pub + 1, plen);
        mbedtls_mpi_write_binary(&s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(Y), pub + 1 + 32, plen);
        nvs_set_blob(h, "vapid_priv", priv, 32);
        nvs_set_blob(h, "vapid_pub", pub, 65);
        nvs_commit(h);
    } else {
        mbedtls_ecp_keypair_init(&s_key);
        mbedtls_ecp_group_load(&s_key.MBEDTLS_PRIVATE(grp), MBEDTLS_ECP_DP_SECP256R1);
        mbedtls_mpi_read_binary(&s_key.MBEDTLS_PRIVATE(d), priv, 32);
        /* load Q */
        mbedtls_mpi_read_binary(&s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(X), pub + 1, 32);
        mbedtls_mpi_read_binary(&s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(Y), pub + 1 + 32, 32);
        s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(Z).MBEDTLS_PRIVATE(p) = NULL;
        mbedtls_mpi_lset(&s_key.MBEDTLS_PRIVATE(Q).MBEDTLS_PRIVATE(Z), 1);
    }
    /* reconstruct pub buffer if loaded */
    if (err == ESP_OK) {
        /* pub already filled */
    } else {
        /* pub filled above */
    }
    /* base64url public key */
    b64url_encode(pub, 65, s_pub_b64, sizeof(s_pub_b64));
    nvs_close(h);
    s_ready = true;
    return ESP_OK;
}

static void load_subs(void) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    int32_t cnt = 0;
    if (nvs_get_i32(h, "sub_count", &cnt) != ESP_OK) cnt = 0;
    if (cnt < 0 || cnt > MAX_SUBS) cnt = 0;
    s_sub_count = (int)cnt;
    for (int i = 0; i < s_sub_count; i++) {
        char key[32];
        size_t sz;
        snprintf(key, sizeof(key), "sub%d_ep", i);
        sz = MAX_EP; nvs_get_str(h, key, s_subs[i].endpoint, &sz);
        snprintf(key, sizeof(key), "sub%d_p256", i);
        sz = MAX_KEY; nvs_get_str(h, key, s_subs[i].p256dh, &sz);
        snprintf(key, sizeof(key), "sub%d_auth", i);
        sz = MAX_AUTH; nvs_get_str(h, key, s_subs[i].auth, &sz);
    }
    nvs_close(h);
}

static void save_subs(void) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i32(h, "sub_count", s_sub_count);
    for (int i = 0; i < MAX_SUBS; i++) {
        char key[32];
        snprintf(key, sizeof(key), "sub%d_ep", i);
        if (i < s_sub_count) nvs_set_str(h, key, s_subs[i].endpoint); else nvs_erase_key(h, key);
        snprintf(key, sizeof(key), "sub%d_p256", i);
        if (i < s_sub_count) nvs_set_str(h, key, s_subs[i].p256dh); else nvs_erase_key(h, key);
        snprintf(key, sizeof(key), "sub%d_auth", i);
        if (i < s_sub_count) nvs_set_str(h, key, s_subs[i].auth); else nvs_erase_key(h, key);
    }
    nvs_commit(h);
    nvs_close(h);
}

esp_err_t web_push_init(void) {
    esp_err_t e = load_or_gen_keys();
    if (e == ESP_OK) load_subs();

    if (!s_mtx) s_mtx = xSemaphoreCreateMutex();
    if (!s_q) s_q = xQueueCreate(4, sizeof(push_msg_t));
    if (!s_mtx || !s_q) {
        s_ready = false;
        ESP_LOGE(TAG, "queue/mutex allocation failed");
        return ESP_ERR_NO_MEM;
    }

    if (!s_task) {
        // Стек в PSRAM: внутренней RAM и так мало, а задача только шлёт HTTP.
        BaseType_t ok = xTaskCreatePinnedToCoreWithCaps(
            web_push_task, "web_push", 8192, NULL, 3, &s_task, 0,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (ok != pdPASS)
            ok = xTaskCreatePinnedToCore(web_push_task, "web_push", 8192, NULL,
                                         3, &s_task, 0);
        if (ok != pdPASS) {
            s_task = NULL;
            s_ready = false;
            ESP_LOGE(TAG, "task create failed");
            return ESP_ERR_NO_MEM;
        }
    }

    s_ready = (e == ESP_OK);
    ESP_LOGI(TAG, "ready, subs=%d", s_sub_count);
    return e;
}

const char *web_push_vapid_public_key(void) {
    return s_pub_b64;
}

esp_err_t web_push_subscribe(const char *endpoint, const char *p256dh, const char *auth) {
    if (!endpoint || !endpoint[0]) return ESP_ERR_INVALID_ARG;
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);

    esp_err_t err = ESP_OK;
    /* update existing */
    for (int i = 0; i < s_sub_count; i++) {
        if (strcmp(s_subs[i].endpoint, endpoint) == 0) {
            if (p256dh) {
                strncpy(s_subs[i].p256dh, p256dh, MAX_KEY - 1);
                s_subs[i].p256dh[MAX_KEY - 1] = '\0';
            }
            if (auth) {
                strncpy(s_subs[i].auth, auth, MAX_AUTH - 1);
                s_subs[i].auth[MAX_AUTH - 1] = '\0';
            }
            save_subs();
            goto done;
        }
    }
    if (s_sub_count >= MAX_SUBS) {
        /* drop oldest */
        memmove(&s_subs[0], &s_subs[1], sizeof(sub_t) * (MAX_SUBS - 1));
        s_sub_count = MAX_SUBS - 1;
    }
    sub_t *s = &s_subs[s_sub_count++];
    strncpy(s->endpoint, endpoint, MAX_EP - 1);
    s->endpoint[MAX_EP - 1] = '\0';
    if (p256dh) {
        strncpy(s->p256dh, p256dh, MAX_KEY - 1);
        s->p256dh[MAX_KEY - 1] = '\0';
    }
    if (auth) {
        strncpy(s->auth, auth, MAX_AUTH - 1);
        s->auth[MAX_AUTH - 1] = '\0';
    }
    save_subs();
done:
    if (s_mtx) xSemaphoreGive(s_mtx);
    return err;
}

esp_err_t web_push_unsubscribe(const char *endpoint) {
    if (!endpoint) return ESP_ERR_INVALID_ARG;
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
    esp_err_t err = ESP_ERR_NOT_FOUND;
    for (int i = 0; i < s_sub_count; i++) {
        if (strcmp(s_subs[i].endpoint, endpoint) == 0) {
            memmove(&s_subs[i], &s_subs[i+1], sizeof(sub_t) * (s_sub_count - i - 1));
            s_sub_count--;
            save_subs();
            err = ESP_OK;
            break;
        }
    }
    if (s_mtx) xSemaphoreGive(s_mtx);
    return err;
}

/* ---- RFC 8188/8291 payload encryption ---------------------------------- */

static int b64url_decode(const char *in, uint8_t *out, size_t outsz) {
    if (!in || !out || outsz == 0) return -1;
    size_t n = strlen(in);
    if (n == 0 || n > 700) return -1;
    char tmp[704];
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        char c = in[i];
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
        tmp[j++] = c;
    }
    while ((j & 3) != 0) tmp[j++] = '=';
    size_t olen = 0;
    if (mbedtls_base64_decode(out, outsz, &olen,
                              (const unsigned char *)tmp, j) != 0)
        return -1;
    return (int)olen;
}

// HKDF-Expand (RFC 5869) с HMAC-SHA256.
static int hkdf_expand(const uint8_t *prk, size_t prk_len,
                       const uint8_t *info, size_t info_len,
                       uint8_t *out, size_t out_len) {
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md || !prk || !out) return -1;
    uint8_t t[32];
    size_t tlen = 0, done = 0;
    uint8_t ctr = 1;
    while (done < out_len && ctr != 0) {
        mbedtls_md_context_t ctx;
        mbedtls_md_init(&ctx);
        int rc = mbedtls_md_setup(&ctx, md, 1);
        if (rc == 0) rc = mbedtls_md_hmac_starts(&ctx, prk, prk_len);
        if (rc == 0 && tlen) rc = mbedtls_md_hmac_update(&ctx, t, tlen);
        if (rc == 0 && info_len)
            rc = mbedtls_md_hmac_update(&ctx, info, info_len);
        if (rc == 0) rc = mbedtls_md_hmac_update(&ctx, &ctr, 1);
        if (rc == 0) rc = mbedtls_md_hmac_finish(&ctx, t);
        mbedtls_md_free(&ctx);
        if (rc != 0) return -1;
        tlen = 32;
        size_t n = out_len - done;
        if (n > tlen) n = tlen;
        memcpy(out + done, t, n);
        done += n;
        ctr++;
    }
    return done == out_len ? 0 : -1;
}

static int hmac_sha256(const uint8_t *key, size_t key_len,
                       const uint8_t *data, size_t data_len, uint8_t out[32]) {
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md) return -1;
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    int rc = mbedtls_md_setup(&ctx, md, 1);
    if (rc == 0) rc = mbedtls_md_hmac_starts(&ctx, key, key_len);
    if (rc == 0 && data_len) rc = mbedtls_md_hmac_update(&ctx, data, data_len);
    if (rc == 0) rc = mbedtls_md_hmac_finish(&ctx, out);
    mbedtls_md_free(&ctx);
    return rc;
}

// Шифрование payload по RFC 8291 (aes128gcm).
static int encrypt_payload(const sub_t *s, const uint8_t *plain, size_t plen,
                           uint8_t *out, size_t out_max, size_t *out_len) {
    if (!s || !plain || !out || !out_len) return -1;

    uint8_t ua_pub[65], auth[32];
    int ua_len = b64url_decode(s->p256dh, ua_pub, sizeof(ua_pub));
    int auth_len = b64url_decode(s->auth, auth, sizeof(auth));
    if (ua_len != 65 || auth_len < 16) return -1;

    mbedtls_ecp_group grp;
    mbedtls_ecp_point ua, srv, shared_p;
    mbedtls_mpi d;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&ua);
    mbedtls_ecp_point_init(&srv);
    mbedtls_ecp_point_init(&shared_p);
    mbedtls_mpi_init(&d);

    int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (rc == 0) rc = mbedtls_ecp_point_read_binary(&grp, &ua, ua_pub, 65);
    if (rc == 0) rc = mbedtls_ecp_check_pubkey(&grp, &ua);
    if (rc == 0) rc = mbedtls_ecp_gen_privkey(&grp, &d, rng_cb, NULL);
    if (rc == 0)
        rc = mbedtls_ecp_mul(&grp, &srv, &d, &grp.G, rng_cb, NULL);
    if (rc == 0)
        rc = mbedtls_ecp_mul(&grp, &shared_p, &d, &ua, rng_cb, NULL);
    if (rc != 0) {
        mbedtls_ecp_point_free(&shared_p);
        mbedtls_mpi_free(&d);
        mbedtls_ecp_point_free(&srv);
        mbedtls_ecp_point_free(&ua);
        mbedtls_ecp_group_free(&grp);
        return -1;
    }

    uint8_t shared[32], srv_pub[65], salt[16];
    size_t srv_len = 0;
    memset(shared, 0, sizeof(shared));
    mbedtls_mpi_write_binary(&shared_p.MBEDTLS_PRIVATE(X), shared, sizeof(shared));
    mbedtls_ecp_point_write_binary(&grp, &srv, MBEDTLS_ECP_PF_UNCOMPRESSED,
                                   &srv_len, srv_pub, sizeof(srv_pub));
    for (int i = 0; i < 16; i++) salt[i] = (uint8_t)esp_random();

    mbedtls_ecp_point_free(&shared_p);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_point_free(&srv);
    mbedtls_ecp_point_free(&ua);
    mbedtls_ecp_group_free(&grp);

    if (srv_len != 65) return -1;

    // RFC 8291: PRK = HMAC(auth_secret, ecdh_secret), затем HKDF-Expand
    // с auth_info; CEK/NONCE выводятся из PRK = HMAC(salt, IKM).
    uint8_t prk_auth[32];
    if (hmac_sha256(auth, 16, shared, sizeof(shared), prk_auth) != 0)
        return -1;

    uint8_t info[14 + 65 + 65];
    memcpy(info, "WebPush: info", 13);
    info[13] = 0x00;
    memcpy(info + 14, ua_pub, 65);
    memcpy(info + 14 + 65, srv_pub, 65);

    uint8_t ikm[32], prk[32], cek[16], nonce[12];
    if (hkdf_expand(prk_auth, sizeof(prk_auth), info, sizeof(info),
                    ikm, sizeof(ikm)) != 0)
        return -1;
    if (hmac_sha256(salt, sizeof(salt), ikm, sizeof(ikm), prk) != 0)
        return -1;
    static const uint8_t info_cek[] = "Content-Encoding: aes128gcm";
    static const uint8_t info_nonce[] = "Content-Encoding: nonce";
    if (hkdf_expand(prk, sizeof(prk), info_cek, sizeof(info_cek), cek, sizeof(cek)) != 0)
        return -1;
    if (hkdf_expand(prk, sizeof(prk), info_nonce, sizeof(info_nonce),
                    nonce, sizeof(nonce)) != 0)
        return -1;

    size_t header = 16 + 4 + 1 + 65;
    if (header + plen + 16 > out_max) return -1;

    memcpy(out, salt, 16);
    out[16] = 0x00; out[17] = 0x00; out[18] = 0x10; out[19] = 0x00; // rs=4096
    out[20] = 65;
    memcpy(out + 21, srv_pub, 65);

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, cek, 128);
    if (rc == 0)
        rc = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, plen,
                                       nonce, sizeof(nonce), NULL, 0,
                                       plain, out + header, 16, out + header + plen);
    mbedtls_gcm_free(&gcm);
    if (rc != 0) return -1;

    *out_len = header + plen + 16;
    return 0;
}

/* Build JWT and send one push. */
static void send_one(sub_t *s, const char *title, const char *body, bool critical) {
    /* audience = origin */
    char aud[128];
    const char *p = strstr(s->endpoint, "://");
    if (!p) return;
    p += 3;
    const char *slash = strchr(p, '/');
    size_t hostlen = slash ? (size_t)(slash - p) : strlen(p);
    if (hostlen + 8 >= sizeof(aud)) return;
    snprintf(aud, sizeof(aud), "https://%.*s", (int)hostlen, p);
    /* if endpoint starts with http:// */
    if (strncmp(s->endpoint, "http://", 7) == 0) {
        snprintf(aud, sizeof(aud), "http://%.*s", (int)hostlen, p);
    }

    /* JWT header.payload */
    char header[] = "{\"typ\":\"JWT\",\"alg\":\"ES256\"}";
    char payload[256];
    int64_t now = (int64_t)(esp_timer_get_time() / 1000000LL);
    snprintf(payload, sizeof(payload), "{\"aud\":\"%s\",\"exp\":%lld,\"sub\":\"mailto:autopilot@local\"}",
             aud, (long long)(now + 43200));

    char b64h[64], b64p[384];
    b64url_encode((const unsigned char *)header, strlen(header), b64h, sizeof(b64h));
    b64url_encode((const unsigned char *)payload, strlen(payload), b64p, sizeof(b64p));

    char signing_input[512];
    snprintf(signing_input, sizeof(signing_input), "%s.%s", b64h, b64p);

    unsigned char hash[32];
    mbedtls_sha256((const unsigned char *)signing_input, strlen(signing_input), hash, 0);

    mbedtls_mpi r, ss;
    mbedtls_mpi_init(&r); mbedtls_mpi_init(&ss);
    int rc = mbedtls_ecdsa_sign(&s_key.MBEDTLS_PRIVATE(grp), &r, &ss, &s_key.MBEDTLS_PRIVATE(d), hash, 32, rng_cb, NULL);
    if (rc != 0) {
        mbedtls_mpi_free(&r); mbedtls_mpi_free(&ss);
        ESP_LOGW(TAG, "sign failed %d", rc);
        return;
    }
    unsigned char sig[64];
    memset(sig, 0, 64);
    size_t rlen = mbedtls_mpi_size(&r);
    size_t slen = mbedtls_mpi_size(&ss);
    if (rlen > 32) rlen = 32;
    if (slen > 32) slen = 32;
    mbedtls_mpi_write_binary(&r, sig + (32 - rlen), rlen);
    mbedtls_mpi_write_binary(&ss, sig + 32 + (32 - slen), slen);
    mbedtls_mpi_free(&r); mbedtls_mpi_free(&ss);

    char b64sig[128];
    b64url_encode(sig, 64, b64sig, sizeof(b64sig));

    char jwt[768];
    snprintf(jwt, sizeof(jwt), "%s.%s", signing_input, b64sig);

    char auth_header[1024];
    snprintf(auth_header, sizeof(auth_header), "vapid t=%s, k=%s", jwt, s_pub_b64);

    /* RFC 8291 payload: {"title","body","critical"} + delimiter 0x02. */
    uint8_t *plain = malloc(512);
    uint8_t *body_enc = malloc(768);
    if (!plain || !body_enc) {
        free(plain);
        free(body_enc);
        return;
    }
    size_t plen = 0;
    cJSON *root = cJSON_CreateObject();
    if (root) {
        cJSON_AddStringToObject(root, "title", title ? title : "Autopilot");
        cJSON_AddStringToObject(root, "body", body ? body : "");
        cJSON_AddBoolToObject(root, "critical", critical);
        char *json = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        if (json) {
            size_t n = strlen(json);
            if (n > 511) n = 511;
            memcpy(plain, json, n);
            plen = n;
            free(json);
        }
    }
    if (plen == 0) {
        const char *fallback = "{\"title\":\"Autopilot\"}";
        plen = strlen(fallback);
        memcpy(plain, fallback, plen);
    }
    plain[plen++] = 0x02;   /* padding delimiter RFC 8188 */

    size_t body_len = 0;
    bool encrypted = (encrypt_payload(s, plain, plen, body_enc,
                                      768, &body_len) == 0);
    free(plain);
    if (!encrypted)
        ESP_LOGW(TAG, "push: payload encryption failed (bad subscription keys)");

    esp_http_client_config_t cfg = {
        .url = s->endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 8000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) { free(body_enc); return; }
    esp_http_client_set_header(c, "Authorization", auth_header);
    esp_http_client_set_header(c, "TTL", "86400");
    if (encrypted) {
        esp_http_client_set_header(c, "Content-Encoding", "aes128gcm");
        esp_http_client_set_header(c, "Content-Type", "application/octet-stream");
        esp_http_client_set_post_field(c, (const char *)body_enc, (int)body_len);
    } else {
        /* Fallback: dataless push, но хотя бы без мусора в теле. */
        esp_http_client_set_header(c, "Content-Length", "0");
    }

    esp_err_t err = esp_http_client_perform(c);
    int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    free(body_enc);
    ESP_LOGI(TAG, "push %s -> %d (%s)", s->endpoint, status,
             esp_err_to_name(err));
    if (status == 410 || status == 404) {
        web_push_unsubscribe(s->endpoint);
    }
}

static void web_push_task(void *arg) {
    (void)arg;
    push_msg_t msg;
    while (1) {
        if (xQueueReceive(s_q, &msg, portMAX_DELAY) != pdTRUE) continue;

        sub_t local[MAX_SUBS];
        int n = 0;
        if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
        n = s_sub_count;
        if (n > MAX_SUBS) n = MAX_SUBS;
        if (n > 0) memcpy(local, s_subs, sizeof(sub_t) * (size_t)n);
        if (s_mtx) xSemaphoreGive(s_mtx);

        for (int i = 0; i < n; i++)
            send_one(&local[i], msg.title, msg.body, msg.critical);
    }
}

void web_push_send(const char *title, const char *body, bool critical) {
    if (!s_ready || !s_q) return;
    push_msg_t msg = { .critical = critical };
    snprintf(msg.title, sizeof(msg.title), "%s", title ? title : "Autopilot");
    snprintf(msg.body, sizeof(msg.body), "%s", body ? body : "");
    if (xQueueSend(s_q, &msg, 0) != pdTRUE)
        ESP_LOGW(TAG, "push queue full, notification dropped");
}

/* HTTP handlers */
static esp_err_t h_vapid(httpd_req_t *req) {
    if (api_check_read_auth(req) != ESP_OK) return api_reject_unauthorized(req);
    char resp[256];
    snprintf(resp, sizeof(resp), "{\"publicKey\":\"%s\"}", s_pub_b64);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t h_subscribe(httpd_req_t *req) {
    if (api_check_auth(req) != ESP_OK) return api_reject_unauthorized(req);
    char buf[1024];
    int n = httpd_req_recv(req, buf, sizeof(buf)-1);
    if (n <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body"); return ESP_FAIL; }
    buf[n] = '\0';
    cJSON *root = cJSON_Parse(buf);
    if (!root) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "json"); return ESP_FAIL; }
    const char *endpoint = NULL, *p256 = NULL, *auth = NULL;
    cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "endpoint");
    if (cJSON_IsString(e)) endpoint = e->valuestring;
    cJSON *keys = cJSON_GetObjectItemCaseSensitive(root, "keys");
    if (keys) {
        cJSON *p = cJSON_GetObjectItemCaseSensitive(keys, "p256dh");
        cJSON *a = cJSON_GetObjectItemCaseSensitive(keys, "auth");
        if (cJSON_IsString(p)) p256 = p->valuestring;
        if (cJSON_IsString(a)) auth = a->valuestring;
    }
    esp_err_t r = web_push_subscribe(endpoint, p256, auth);
    cJSON_Delete(root);
    if (r != ESP_OK) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "subscribe failed"); return ESP_FAIL; }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t h_unsubscribe(httpd_req_t *req) {
    if (api_check_auth(req) != ESP_OK) return api_reject_unauthorized(req);
    char buf[512];
    int n = httpd_req_recv(req, buf, sizeof(buf)-1);
    if (n <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body"); return ESP_FAIL; }
    buf[n] = '\0';
    cJSON *root = cJSON_Parse(buf);
    const char *endpoint = NULL;
    if (root) {
        cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "endpoint");
        if (cJSON_IsString(e)) endpoint = e->valuestring;
    }
    if (endpoint) web_push_unsubscribe(endpoint);
    if (root) cJSON_Delete(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t h_test(httpd_req_t *req) {
    if (api_check_auth(req) != ESP_OK) return api_reject_unauthorized(req);
    web_push_send("Autopilot", "Тестовое уведомление", false);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

void web_push_register(httpd_handle_t srv) {
    httpd_uri_t uris[] = {
        { .uri="/api/push/vapid", .method=HTTP_GET, .handler=h_vapid },
        { .uri="/api/push/subscribe", .method=HTTP_POST, .handler=h_subscribe },
        { .uri="/api/push/unsubscribe", .method=HTTP_POST, .handler=h_unsubscribe },
        { .uri="/api/push/test", .method=HTTP_POST, .handler=h_test },
    };
    for (size_t i = 0; i < sizeof(uris)/sizeof(*uris); i++) {
        esp_err_t err = rate_limit_register(srv, &uris[i]);
        if (err != ESP_OK) {
            ESP_LOGW("web_push", "register %s failed: %s",
                     uris[i].uri, esp_err_to_name(err));
        }
    }
}
