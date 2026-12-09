#include "fota.h"
#include "core/events.h"
#include "esp_err.h"
#include <stdbool.h>
#include <string.h>

/* Ссылка из QR: только HTTPS, разумная длина, без пробелов и управляющих
 * байтов. Иначе в загрузчик уходит мусор и OTA падает уже после старта. */
static bool qr_url_ok(const char *s) {
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 12 || n > 512) return false;
    if (strncmp(s, "https://", 8) != 0) return false;
    const char *host = s + 8;
    if (*host == '\0' || *host == '/') return false;
    if (!strchr(host, '.')) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c <= 0x20 || c == 0x7f) return false;
    }
    return true;
}

esp_err_t ota_flash_from_qr(const char *qr_payload) {
    if (!qr_url_ok(qr_payload)) {
        events_log(EVENT_WARNING, "OTA QR: rejected payload");
        return ESP_ERR_INVALID_ARG;
    }
    return fota_flash_from_url(qr_payload);
}
