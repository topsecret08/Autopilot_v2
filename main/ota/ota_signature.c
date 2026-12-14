#include "ota_signature.h"
#include "ota_pubkey.h"

#include "esp_log.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"

#include <stdlib.h>
#include <string.h>

static const char *TAG = "OTA_SIG";

#define SIG_MAGIC "ATKSIG01"
#define SIG_MAGIC_LEN 8
#define SIG_FIXED_LEN (2 + SIG_MAGIC_LEN)
#define SIG_MAX_LEN 80
#define SIG_MIN_LEN 8
#define HASH_CHUNK 4096

esp_err_t ota_signature_verify(const esp_partition_t *part, size_t total_len, size_t *image_len) {
    if (!part || !image_len) return ESP_ERR_INVALID_ARG;
    *image_len = 0;
    if (total_len <= SIG_FIXED_LEN + SIG_MIN_LEN || total_len > part->size) return ESP_ERR_INVALID_SIZE;

    uint8_t tail[SIG_FIXED_LEN];
    esp_err_t err = esp_partition_read(part, total_len - SIG_FIXED_LEN, tail, sizeof(tail));
    if (err != ESP_OK) return err;
    if (memcmp(tail + 2, SIG_MAGIC, SIG_MAGIC_LEN) != 0) {
        ESP_LOGE(TAG, "no signature trailer");
        return ESP_ERR_NOT_FOUND;
    }

    size_t sig_len = ((size_t)tail[0] << 8) | tail[1];
    if (sig_len < SIG_MIN_LEN || sig_len > SIG_MAX_LEN || sig_len + SIG_FIXED_LEN >= total_len) {
        ESP_LOGE(TAG, "bad signature length %u", (unsigned)sig_len);
        return ESP_FAIL;
    }
    const size_t payload_len = total_len - SIG_FIXED_LEN - sig_len;

    uint8_t sig[SIG_MAX_LEN];
    err = esp_partition_read(part, payload_len, sig, sig_len);
    if (err != ESP_OK) return err;

    uint8_t *buf = malloc(HASH_CHUNK);
    if (!buf) return ESP_ERR_NO_MEM;

    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    int rc = mbedtls_sha256_starts(&sha, 0);
    size_t off = 0;
    while (rc == 0 && off < payload_len) {
        size_t n = payload_len - off;
        if (n > HASH_CHUNK) n = HASH_CHUNK;
        err = esp_partition_read(part, off, buf, n);
        if (err != ESP_OK) break;
        rc = mbedtls_sha256_update(&sha, buf, n);
        off += n;
    }
    free(buf);
    uint8_t hash[32];
    if (err == ESP_OK && rc == 0) rc = mbedtls_sha256_finish(&sha, hash);
    mbedtls_sha256_free(&sha);
    if (err != ESP_OK) return err;
    if (rc != 0) return ESP_FAIL;

    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_ecdsa_context ctx;
    mbedtls_ecdsa_init(&ctx);
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (rc == 0) rc = mbedtls_ecp_point_read_binary(&grp, &Q, OTA_SIGN_PUBKEY, sizeof(OTA_SIGN_PUBKEY));
    if (rc == 0) rc = mbedtls_ecp_check_pubkey(&grp, &Q);
    if (rc == 0) rc = mbedtls_ecp_set_public_key(MBEDTLS_ECP_DP_SECP256R1, &ctx, &Q);
    // sign_firmware.py выдаёт ASN.1 DER, а не два объекта mbedtls_mpi.
    if (rc == 0) rc = mbedtls_ecdsa_read_signature(&ctx, hash, sizeof(hash), sig, sig_len);
    mbedtls_ecdsa_free(&ctx);
    mbedtls_ecp_point_free(&Q);
    mbedtls_ecp_group_free(&grp);

    if (rc != 0) {
        ESP_LOGE(TAG, "signature check failed (mbedtls %d)", rc);
        return ESP_FAIL;
    }
    *image_len = payload_len;
    ESP_LOGI(TAG, "image signature OK (%u bytes)", (unsigned)*image_len);
    return ESP_OK;
}
