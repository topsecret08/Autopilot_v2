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

#include "mbedtls/base64.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static mbedtls_ecp_keypair s_key;
static char s_pub_b64[128];
static sub_t s_subs[MAX_SUBS];
static int s_sub_count = 0;
static bool s_ready = false;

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
    ESP_LOGI(TAG, "ready, subs=%d", s_sub_count);
    return e;
}

const char *web_push_vapid_public_key(void) {
    return s_pub_b64;
}

esp_err_t web_push_subscribe(const char *endpoint, const char *p256dh, const char *auth) {
    if (!endpoint || !endpoint[0]) return ESP_ERR_INVALID_ARG;
    /* update existing */
    for (int i = 0; i < s_sub_count; i++) {
        if (strcmp(s_subs[i].endpoint, endpoint) == 0) {
            if (p256dh) strncpy(s_subs[i].p256dh, p256dh, MAX_KEY-1);
            if (auth) strncpy(s_subs[i].auth, auth, MAX_AUTH-1);
            save_subs();
            return ESP_OK;
        }
    }
    if (s_sub_count >= MAX_SUBS) {
        /* drop oldest */
        memmove(&s_subs[0], &s_subs[1], sizeof(sub_t)*(MAX_SUBS-1));
        s_sub_count = MAX_SUBS - 1;
    }
    sub_t *s = &s_subs[s_sub_count++];
    strncpy(s->endpoint, endpoint, MAX_EP-1);
    if (p256dh) strncpy(s->p256dh, p256dh, MAX_KEY-1);
    if (auth) strncpy(s->auth, auth, MAX_AUTH-1);
    save_subs();
    return ESP_OK;
}

esp_err_t web_push_unsubscribe(const char *endpoint) {
    for (int i = 0; i < s_sub_count; i++) {
        if (strcmp(s_subs[i].endpoint, endpoint) == 0) {
            memmove(&s_subs[i], &s_subs[i+1], sizeof(sub_t)*(s_sub_count-i-1));
            s_sub_count--;
            save_subs();
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* Build JWT and send dataless push to one subscription. */
static void send_one(sub_t *s) {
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
    snprintf(payload, sizeof(payload), "{\"aud\":\"%s\",\"exp\":%lld,\"sub\":\"mailto:automatika@local\"}",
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

    esp_http_client_config_t cfg = {
        .url = s->endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 8000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return;
    esp_http_client_set_header(c, "Authorization", auth_header);
    esp_http_client_set_header(c, "TTL", "86400");
    esp_http_client_set_header(c, "Content-Length", "0");

    esp_err_t err = esp_http_client_perform(c);
    int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    ESP_LOGI(TAG, "push %s -> %d", s->endpoint, status);
    if (status == 410 || status == 404) {
        web_push_unsubscribe(s->endpoint);
    }
}

void web_push_send(const char *title, const char *body, bool critical) {
    (void)title; (void)body; (void)critical;
    if (!s_ready) return;
    for (int i = 0; i < s_sub_count; i++) {
        send_one(&s_subs[i]);
    }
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
    web_push_send("Automatika", "Тестовое уведомление", false);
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