#include "ota_signature.h"
#include "ota_pubkey.h"

#include "esp_idf_version.h"
#include "esp_log.h"
#include "mbedtls/error.h"
#if ESP_IDF_VERSION_MAJOR >= 6
#include "psa/crypto.h"
#else
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"
#endif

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
    *image_len = total_len - SIG_FIXED_LEN - sig_len;

    uint8_t sig[SIG_MAX_LEN];
    err = esp_partition_read(part, *image_len, sig, sig_len);
    if (err != ESP_OK) return err;

    uint8_t *buf = malloc(HASH_CHUNK);
    if (!buf) return ESP_ERR_NO_MEM;

#if ESP_IDF_VERSION_MAJOR >= 6
    // IDF 6.x (Mbed TLS 4.x): легаси mbedtls_sha*/ecdsa удалены, используется PSA.
    // sign_firmware.py пишет DER-подпись — именно её формат ожидает psa_verify_hash().
    if (psa_crypto_init() != PSA_SUCCESS) {
        free(buf);
        ESP_LOGE(TAG, "psa_crypto_init failed");
        return ESP_FAIL;
    }

    psa_hash_operation_t hash_op = PSA_HASH_OPERATION_INIT;
    psa_status_t status = psa_hash_setup(&hash_op, PSA_ALG_SHA_256);
    size_t off = 0;
    while (status == PSA_SUCCESS && off < *image_len) {
        size_t n = *image_len - off;
        if (n > HASH_CHUNK) n = HASH_CHUNK;
        err = esp_partition_read(part, off, buf, n);
        if (err != ESP_OK) break;
        status = psa_hash_update(&hash_op, buf, n);
        off += n;
    }
    free(buf);
    if (err != ESP_OK) {
        psa_hash_abort(&hash_op);
        return err;
    }

    uint8_t hash[PSA_HASH_MAX_SIZE];
    size_t hash_len = 0;
    if (status == PSA_SUCCESS) {
        status = psa_hash_finish(&hash_op, hash, sizeof(hash), &hash_len);
    } else {
        psa_hash_abort(&hash_op);
    }
    if (status != PSA_SUCCESS || hash_len != 32) {
        ESP_LOGE(TAG, "hash failed (PSA %d)", (int)status);
        return ESP_FAIL;
    }

    psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attrs, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attrs, 256);
    psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_VERIFY_HASH);
    psa_set_key_algorithm(&attrs, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t key_id = 0;
    status = psa_import_key(&attrs, OTA_SIGN_PUBKEY, sizeof(OTA_SIGN_PUBKEY), &key_id);
    if (status != PSA_SUCCESS) {
        ESP_LOGE(TAG, "psa_import_key failed (PSA %d)", (int)status);
        return ESP_FAIL;
    }

    status = psa_verify_hash(key_id, PSA_ALG_ECDSA(PSA_ALG_SHA_256),
                             hash, hash_len, sig, sig_len);
    psa_destroy_key(key_id);
    if (status != PSA_SUCCESS) {
        ESP_LOGE(TAG, "signature check failed (PSA %d)", (int)status);
        return ESP_FAIL;
    }
#else
    // IDF 5.x: классический mbedtls API (SHA-256 + ECDSA P-256).
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    size_t off = 0;
    while (off < *image_len) {
        size_t n = *image_len - off;
        if (n > HASH_CHUNK) n = HASH_CHUNK;
        err = esp_partition_read(part, off, buf, n);
        if (err != ESP_OK) break;
        mbedtls_sha256_update(&sha, buf, n);
        off += n;
    }
    free(buf);
    uint8_t hash[32];
    if (err == ESP_OK) mbedtls_sha256_finish(&sha, hash);
    mbedtls_sha256_free(&sha);
    if (err != ESP_OK) return err;

    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (rc == 0) rc = mbedtls_ecp_point_read_binary(&grp, &Q, OTA_SIGN_PUBKEY, sizeof(OTA_SIGN_PUBKEY));
    if (rc == 0) rc = mbedtls_ecp_check_pubkey(&grp, &Q);
    if (rc == 0) rc = mbedtls_ecdsa_verify(&grp, hash, sizeof(hash), &Q, sig, sig_len);
    mbedtls_ecp_point_free(&Q);
    mbedtls_ecp_group_free(&grp);
    if (rc != 0) {
        ESP_LOGE(TAG, "signature check failed (mbedtls %d)", rc);
        return ESP_FAIL;
    }
#endif

    ESP_LOGI(TAG, "image signature OK (%u bytes)", (unsigned)*image_len);
    return ESP_OK;
}
