#include "web_server.h"
#include "web_api.h"
#include "web_push.h"
#include "web_alice.h"
#include "actuator_test.h"
#include "rate_limit.h"
#include "https_server.h"
#include "core/events.h"
#include "core/flags.h"
#include "core/flash_fs.h"
#include "core/watchdog.h"
#include "net/wifi_prov.h"
#include "config.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>

static const char *TAG = "WEB";
static httpd_handle_t s_srv = NULL;      // HTTP  :80
static httpd_handle_t s_https = NULL;    // HTTPS :443 (PWA)

// ------------------------------------------------------------------
// Встроенные ассеты (EMBED_FILES) — быстрый путь без файловой системы.
// Файлы лежат в ../littlefs (см. main/CMakeLists.txt). IDF берёт basename,
// поэтому имена символов остались прежними.
// ------------------------------------------------------------------
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");
extern const uint8_t app_js_start[]     asm("_binary_app_js_start");
extern const uint8_t app_js_end[]       asm("_binary_app_js_end");
extern const uint8_t ux_js_start[]      asm("_binary_ux_js_start");
extern const uint8_t ux_js_end[]        asm("_binary_ux_js_end");
extern const uint8_t ux_v3_js_start[]   asm("_binary_ux_v3_js_start");
extern const uint8_t ux_v3_js_end[]     asm("_binary_ux_v3_js_end");
extern const uint8_t qr_js_start[]      asm("_binary_qr_js_start");
extern const uint8_t qr_js_end[]        asm("_binary_qr_js_end");
extern const uint8_t menu_js_start[]    asm("_binary_menu_js_start");
extern const uint8_t menu_js_end[]      asm("_binary_menu_js_end");
extern const uint8_t gestures_js_start[] asm("_binary_gestures_js_start");
extern const uint8_t gestures_js_end[]   asm("_binary_gestures_js_end");
extern const uint8_t tab_swipe_js_start[] asm("_binary_tab_swipe_js_start");
extern const uint8_t tab_swipe_js_end[]   asm("_binary_tab_swipe_js_end");
extern const uint8_t swipe_delete_js_start[] asm("_binary_swipe_delete_js_start");
extern const uint8_t swipe_delete_js_end[]   asm("_binary_swipe_delete_js_end");
extern const uint8_t pull_refresh_js_start[] asm("_binary_pull_refresh_js_start");
extern const uint8_t pull_refresh_js_end[]   asm("_binary_pull_refresh_js_end");
extern const uint8_t session_widget_js_start[] asm("_binary_session_widget_js_start");
extern const uint8_t session_widget_js_end[]   asm("_binary_session_widget_js_end");
extern const uint8_t storage_status_js_start[] asm("_binary_storage_status_js_start");
extern const uint8_t storage_status_js_end[]   asm("_binary_storage_status_js_end");
extern const uint8_t device_settings_js_start[] asm("_binary_device_settings_js_start");
extern const uint8_t device_settings_js_end[]   asm("_binary_device_settings_js_end");
extern const uint8_t hmi_service_js_start[] asm("_binary_hmi_service_js_start");
extern const uint8_t hmi_service_js_end[]   asm("_binary_hmi_service_js_end");
extern const uint8_t uplot_js_start[] asm("_binary_uPlot_iife_min_js_start");
extern const uint8_t uplot_js_end[]   asm("_binary_uPlot_iife_min_js_end");
extern const uint8_t uplot_css_start[] asm("_binary_uPlot_min_css_start");
extern const uint8_t uplot_css_end[]   asm("_binary_uPlot_min_css_end");
extern const uint8_t tokens_css_start[] asm("_binary_tokens_css_start");
extern const uint8_t tokens_css_end[]   asm("_binary_tokens_css_end");
extern const uint8_t tokens_generated_css_start[] asm("_binary_tokens_generated_css_start");
extern const uint8_t tokens_generated_css_end[]   asm("_binary_tokens_generated_css_end");
extern const uint8_t components_css_start[] asm("_binary_components_css_start");
extern const uint8_t components_css_end[]   asm("_binary_components_css_end");
extern const uint8_t widget_css_start[] asm("_binary_widget_css_start");
extern const uint8_t widget_css_end[]   asm("_binary_widget_css_end");
extern const uint8_t widget_html_start[] asm("_binary_widget_html_start");
extern const uint8_t widget_html_end[]   asm("_binary_widget_html_end");
extern const uint8_t widget_js_start[]  asm("_binary_widget_js_start");
extern const uint8_t widget_js_end[]    asm("_binary_widget_js_end");
extern const uint8_t manifest_start[]   asm("_binary_manifest_json_start");
extern const uint8_t manifest_end[]     asm("_binary_manifest_json_end");
extern const uint8_t sw_js_start[]      asm("_binary_sw_js_start");
extern const uint8_t sw_js_end[]        asm("_binary_sw_js_end");
extern const uint8_t offline_html_start[] asm("_binary_offline_html_start");
extern const uint8_t offline_html_end[]   asm("_binary_offline_html_end");
extern const uint8_t icon_192_png_start[] asm("_binary_icon_192_png_start");
extern const uint8_t icon_192_png_end[]   asm("_binary_icon_192_png_end");
extern const uint8_t icon_512_png_start[] asm("_binary_icon_512_png_start");
extern const uint8_t icon_512_png_end[]   asm("_binary_icon_512_png_end");
extern const uint8_t icon_maskable_512_png_start[] asm("_binary_icon_maskable_512_png_start");
extern const uint8_t icon_maskable_512_png_end[]   asm("_binary_icon_maskable_512_png_end");
extern const uint8_t apple_touch_icon_png_start[] asm("_binary_apple_touch_icon_png_start");
extern const uint8_t apple_touch_icon_png_end[]   asm("_binary_apple_touch_icon_png_end");

// ------------------------------------------------------------------
// Общие заголовки
// ------------------------------------------------------------------
static void set_security_headers(httpd_req_t *r) {
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
    // connect-src нужен для WebSocket: 'self' не покрывает ws:/wss:.
    httpd_resp_set_hdr(r, "Content-Security-Policy",
        "default-src 'self'; "
        "script-src 'self'; "
        "style-src 'self'; "
        "img-src 'self' data:; "
        "connect-src 'self' ws: wss:; "
        "object-src 'none'; base-uri 'none'; frame-ancestors 'none'");
}

// Кэширование: HTML, service worker и код приложения — всегда свежие
// (браузер перепроверяет их по ETag и получает 304, если файл не изменился).
// vendor и иконки меняются редко — их можно держать в кэше неделю.
static const char *cache_for(const char *path) {
    if (strstr(path, ".html") || strcmp(path, "/") == 0) return "no-cache";
    if (strstr(path, "sw.js")) return "no-cache";
    if (strstr(path, "/vendor/")) return "public, max-age=604800";
    if (strstr(path, ".css") || strstr(path, ".js")) return "no-cache";
    if (strstr(path, ".json")) return "no-cache";
    if (strstr(path, ".png") || strstr(path, ".svg") || strstr(path, ".ico"))
        return "public, max-age=604800";
    return "no-cache";
}

// FNV-1a по встроенному файлу: ETag меняется сразу после OTA, даже если
// версия прошивки и URL не менялись. Это убирает «залипший» старый UI.
static uint32_t asset_etag(const uint8_t *start, const uint8_t *end) {
    uint32_t h = 2166136261u;
    for (const uint8_t *p = start; p < end; p++) {
        h ^= (uint32_t)*p;
        h *= 16777619u;
    }
    return h;
}

static esp_err_t send_embedded(httpd_req_t *r, const char *path, const char *type,
                               const uint8_t *start, const uint8_t *end) {
    set_security_headers(r);
    httpd_resp_set_type(r, type);
    httpd_resp_set_hdr(r, "Cache-Control", cache_for(path));
    char etag[16];
    snprintf(etag, sizeof(etag), "\"%08x\"", (unsigned)asset_etag(start, end));
    httpd_resp_set_hdr(r, "ETag", etag);
    char inm[48];
    if (httpd_req_get_hdr_value_str(r, "If-None-Match", inm, sizeof(inm)) == ESP_OK) {
        const char *v = inm;
        while (*v == ' ') v++;
        if (v[0] == 'W' && v[1] == '/') v += 2;
        if (strcmp(v, etag) == 0) {
            httpd_resp_set_status(r, "304 Not Modified");
            return httpd_resp_send(r, NULL, 0);
        }
    }
    return httpd_resp_send(r, (const char *)start, (ssize_t)(end - start));
}

// ------------------------------------------------------------------
// Обработчики оболочки
// ------------------------------------------------------------------
static esp_err_t h_index(httpd_req_t *r) {
    return send_embedded(r, "/index.html", "text/html; charset=utf-8",
                         index_html_start, index_html_end);
}
static esp_err_t h_appjs(httpd_req_t *r) {
    return send_embedded(r, "/js/app.js", "application/javascript; charset=utf-8",
                         app_js_start, app_js_end);
}
static esp_err_t h_uxjs(httpd_req_t *r) {
    return send_embedded(r, "/js/ux.js", "application/javascript; charset=utf-8",
                         ux_js_start, ux_js_end);
}
static esp_err_t h_uxv3js(httpd_req_t *r) {
    return send_embedded(r, "/js/ux-v3.js", "application/javascript; charset=utf-8",
                         ux_v3_js_start, ux_v3_js_end);
}
static esp_err_t h_qrjs(httpd_req_t *r) {
    return send_embedded(r, "/js/qr.js", "application/javascript; charset=utf-8",
                         qr_js_start, qr_js_end);
}
static esp_err_t h_menujs(httpd_req_t *r) {
    return send_embedded(r, "/js/menu.js", "application/javascript; charset=utf-8",
                         menu_js_start, menu_js_end);
}
static esp_err_t h_gesturesjs(httpd_req_t *r) {
    return send_embedded(r, "/js/gestures.js", "application/javascript; charset=utf-8",
                         gestures_js_start, gestures_js_end);
}
static esp_err_t h_tabswipejs(httpd_req_t *r) {
    return send_embedded(r, "/js/tab-swipe.js", "application/javascript; charset=utf-8",
                         tab_swipe_js_start, tab_swipe_js_end);
}
static esp_err_t h_swipedeletejs(httpd_req_t *r) {
    return send_embedded(r, "/js/swipe-delete.js", "application/javascript; charset=utf-8",
                         swipe_delete_js_start, swipe_delete_js_end);
}
static esp_err_t h_pullrefreshjs(httpd_req_t *r) {
    return send_embedded(r, "/js/pull-refresh.js", "application/javascript; charset=utf-8",
                         pull_refresh_js_start, pull_refresh_js_end);
}
static esp_err_t h_sessionwidgetjs(httpd_req_t *r) {
    return send_embedded(r, "/js/session-widget.js", "application/javascript; charset=utf-8",
                         session_widget_js_start, session_widget_js_end);
}
static esp_err_t h_storagestatusjs(httpd_req_t *r) {
    return send_embedded(r, "/js/storage-status.js", "application/javascript; charset=utf-8",
                         storage_status_js_start, storage_status_js_end);
}
static esp_err_t h_devicesettingsjs(httpd_req_t *r) {
    return send_embedded(r, "/js/device-settings.js", "application/javascript; charset=utf-8",
                         device_settings_js_start, device_settings_js_end);
}
static esp_err_t h_hmiservicejs(httpd_req_t *r) {
    return send_embedded(r, "/js/hmi-service.js", "application/javascript; charset=utf-8",
                         hmi_service_js_start, hmi_service_js_end);
}
static esp_err_t h_widget(httpd_req_t *r) {
    return send_embedded(r, "/widget.html", "text/html; charset=utf-8",
                         widget_html_start, widget_html_end);
}
static esp_err_t h_widgetjs(httpd_req_t *r) {
    return send_embedded(r, "/js/widget.js", "application/javascript; charset=utf-8",
                         widget_js_start, widget_js_end);
}
static esp_err_t h_widgetcss(httpd_req_t *r) {
    return send_embedded(r, "/css/widget.css", "text/css; charset=utf-8",
                         widget_css_start, widget_css_end);
}
static esp_err_t h_uplotjs(httpd_req_t *r) {
    return send_embedded(r, "/vendor/uPlot.iife.min.js",
                         "application/javascript; charset=utf-8",
                         uplot_js_start, uplot_js_end);
}
static esp_err_t h_uplotcss(httpd_req_t *r) {
    return send_embedded(r, "/vendor/uPlot.min.css", "text/css; charset=utf-8",
                         uplot_css_start, uplot_css_end);
}
static esp_err_t h_tokens(httpd_req_t *r) {
    return send_embedded(r, "/css/tokens.css", "text/css; charset=utf-8",
                         tokens_css_start, tokens_css_end);
}
// tokens.css imports this generated file: it must be served too, otherwise
// every var(--ds-*) in the PWA resolves to nothing on the device.
static esp_err_t h_tokens_generated(httpd_req_t *r) {
    return send_embedded(r, "/css/tokens.generated.css", "text/css; charset=utf-8",
                         tokens_generated_css_start, tokens_generated_css_end);
}
static esp_err_t h_components(httpd_req_t *r) {
    return send_embedded(r, "/css/components.css", "text/css; charset=utf-8",
                         components_css_start, components_css_end);
}
static esp_err_t h_manifest(httpd_req_t *r) {
    return send_embedded(r, "/manifest.json", "application/manifest+json; charset=utf-8",
                         manifest_start, manifest_end);
}

// Service Worker обязан отдаваться с корня scope и без агрессивного кэша,
// иначе браузер не увидит новую версию после OTA.
static esp_err_t h_sw(httpd_req_t *r) {
    set_security_headers(r);
    httpd_resp_set_type(r, "application/javascript; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(r, "Service-Worker-Allowed", "/");
    return httpd_resp_send(r, (const char *)sw_js_start,
                           (ssize_t)(sw_js_end - sw_js_start));
}

static esp_err_t h_offline(httpd_req_t *r) {
    return send_embedded(r, "/offline.html", "text/html; charset=utf-8",
                         offline_html_start, offline_html_end);
}
static esp_err_t h_icon192(httpd_req_t *r) {
    return send_embedded(r, "/icons/icon-192.png", "image/png",
                         icon_192_png_start, icon_192_png_end);
}
static esp_err_t h_icon512(httpd_req_t *r) {
    return send_embedded(r, "/icons/icon-512.png", "image/png",
                         icon_512_png_start, icon_512_png_end);
}
static esp_err_t h_icon_maskable(httpd_req_t *r) {
    return send_embedded(r, "/icons/icon-maskable-512.png", "image/png",
                         icon_maskable_512_png_start, icon_maskable_512_png_end);
}
static esp_err_t h_apple_icon(httpd_req_t *r) {
    return send_embedded(r, "/icons/apple-touch-icon.png", "image/png",
                         apple_touch_icon_png_start, apple_touch_icon_png_end);
}

// Публичный сертификат: нужен, чтобы установить его в доверенные на
// телефоне. Приватный ключ (key.pem) не отдаётся ни при каких условиях.
static esp_err_t h_cert(httpd_req_t *r) {
    const char *pem = https_server_cert_pem();
    if (!pem) {
        httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "HTTPS is not running");
        return ESP_FAIL;
    }
    set_security_headers(r);
    httpd_resp_set_type(r, "application/x-pem-file");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Content-Disposition",
                       "attachment; filename=\"autopilot-cert.pem\"");
    return httpd_resp_sendstr(r, pem);
}

// ------------------------------------------------------------------
// LittleFS: пользовательские файлы из /lfs/www, затем /lfs.
// Регистрируется последним как "/*" и не перекрывает встроенные ассеты.
// ------------------------------------------------------------------
static const char *mime_for(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) return "application/octet-stream";
    if (!strcasecmp(dot, ".html") || !strcasecmp(dot, ".htm")) return "text/html; charset=utf-8";
    if (!strcasecmp(dot, ".js"))   return "application/javascript; charset=utf-8";
    if (!strcasecmp(dot, ".css"))  return "text/css; charset=utf-8";
    if (!strcasecmp(dot, ".json")) return "application/json; charset=utf-8";
    if (!strcasecmp(dot, ".png"))  return "image/png";
    if (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) return "image/jpeg";
    if (!strcasecmp(dot, ".svg"))  return "image/svg+xml";
    if (!strcasecmp(dot, ".ico"))  return "image/x-icon";
    if (!strcasecmp(dot, ".txt"))  return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

static bool uri_safe(const char *uri) {
    if (!uri || uri[0] != '/') return false;
    if (strstr(uri, "..") || strchr(uri, '\\') || strchr(uri, '\r') ||
        strchr(uri, '\n')) return false;
    return strlen(uri) < 96;
}

static bool uri_private(const char *uri) {
    // Служебные файлы littlefs не отдаём через статический обработчик:
    // только через API. Особенно key.pem и backup.json.
    return strncmp(uri, "/profiles", 9) == 0 ||
           strncmp(uri, "/scripts", 8) == 0 ||
           strcmp(uri, "/backup.json") == 0 ||
           strstr(uri, ".pem") != NULL ||
           strcmp(uri, "/key.pem") == 0 ||
           strcmp(uri, "/cert.pem") == 0;
}

static esp_err_t h_static(httpd_req_t *r) {
    char uri[128];
    size_t n = strlen(r->uri);
    if (n >= sizeof(uri)) {
        httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "Not found");
        return ESP_FAIL;
    }
    memcpy(uri, r->uri, n + 1);

    // Отрезаем query string.
    char *q = strchr(uri, '?');
    if (q) *q = '\0';

    if (!uri_safe(uri) || !flash_fs_ready() || uri_private(uri)) {
        httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "Not found");
        return ESP_FAIL;
    }

    if (uri[0] == '/' && uri[1] == '\0')
        snprintf(uri, sizeof(uri), "%s", "/index.html");

    char path[160];
    snprintf(path, sizeof(path), LFS_MOUNT_POINT "/www%s", uri);

    // Отдаём только содержимое /lfs/www. Файлы в корне /lfs (профили,
    // скрипты, резервные копии, сертификаты) не должны быть доступны
    // статикой: для них есть API.
    // Проверяем тип уже открытого файла: между stat и fopen файл могли подменить.
    FILE *f = fopen(path, "r");
    struct stat st;
    if (!f || fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (f) fclose(f);
        httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "Not found");
        return ESP_FAIL;
    }

    set_security_headers(r);
    httpd_resp_set_type(r, mime_for(path));
    httpd_resp_set_hdr(r, "Cache-Control", cache_for(path));

    char buf[1024];
    size_t rd;
    while ((rd = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(r, buf, rd) != ESP_OK) {
            fclose(f);
            httpd_resp_send_chunk(r, NULL, 0);
            return ESP_FAIL;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(r, NULL, 0);
    return ESP_OK;
}

// ------------------------------------------------------------------
// HTTP -> HTTPS (только при WEB_HTTPS_REDIRECT=1).
// Обработчик регистрируется как fallback: конкретные /api/* хендлеры
// имеют приоритет, поэтому API и Telegram-webhook не ломаются.
// ------------------------------------------------------------------
static esp_err_t h_https_redirect(httpd_req_t *r) {
    char host[80];
    if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK) {
        strncpy(host, WEB_CERT_CN, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';
    }

    // Отрезаем :80, если браузер прислал его явно.
    char *colon = strchr(host, ':');
    if (colon && strchr(colon + 1, ':') == NULL) *colon = '\0';

    // Host приходит от клиента: без фильтра он превращает 301 в открытый
    // редирект на чужой домен. Разрешаем только буквы, цифры, точку и дефис.
    bool host_ok = host[0] != '\0';
    for (const char *c = host; *c; c++) {
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '.' || *c == '-')) {
            host_ok = false;
            break;
        }
    }
    if (!host_ok) snprintf(host, sizeof(host), "%s", WEB_CERT_CN);

    // Собираем Location без snprintf: gcc видит возможное усечение и валит
    // сборку с -Werror=format-truncation.
    size_t hl = strlen(host);
    size_t ul = strlen(r->uri);
    char url[224];
    if (hl + ul + 9 > sizeof(url)) {
        httpd_resp_send_err(r, HTTPD_414_URI_TOO_LONG, "URI too long");
        return ESP_FAIL;
    }
    size_t off = 0;
    memcpy(url, "https://", 8);
    off = 8;
    memcpy(url + off, host, hl);
    off += hl;
    memcpy(url + off, r->uri, ul);
    off += ul;
    url[off] = '\0';

    httpd_resp_set_status(r, "301 Moved Permanently");
    httpd_resp_set_hdr(r, "Location", url);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, NULL, 0);
}

// ------------------------------------------------------------------
// Регистрация обработчиков. Статика и API разделены: при включённом
// WEB_HTTPS_REDIRECT статику на HTTP не регистрируем вообще, иначе
// catch-all редирект никогда не сработает — конкретные обработчики имеют
// приоритет над "/*".
// ------------------------------------------------------------------
// Встроенная статика: одна таблица для HTTP и HTTPS. В режиме настройки
// HTTP отдаёт эти же ресурсы напрямую (без редиректа на HTTPS).
static const httpd_uri_t s_static_uris[] = {
        { .uri="/",              .method=HTTP_GET, .handler=h_index },
        { .uri="/index.html",    .method=HTTP_GET, .handler=h_index },
        { .uri="/js/app.js",     .method=HTTP_GET, .handler=h_appjs },
        { .uri="/js/ux.js",      .method=HTTP_GET, .handler=h_uxjs },
        { .uri="/js/ux-v3.js",   .method=HTTP_GET, .handler=h_uxv3js },
        { .uri="/js/qr.js",      .method=HTTP_GET, .handler=h_qrjs },
        { .uri="/js/menu.js",    .method=HTTP_GET, .handler=h_menujs },
        { .uri="/js/gestures.js", .method=HTTP_GET, .handler=h_gesturesjs },
        { .uri="/js/tab-swipe.js", .method=HTTP_GET, .handler=h_tabswipejs },
        { .uri="/js/swipe-delete.js", .method=HTTP_GET, .handler=h_swipedeletejs },
        { .uri="/js/pull-refresh.js", .method=HTTP_GET, .handler=h_pullrefreshjs },
        { .uri="/js/session-widget.js", .method=HTTP_GET, .handler=h_sessionwidgetjs },
        { .uri="/js/storage-status.js", .method=HTTP_GET, .handler=h_storagestatusjs },
        { .uri="/js/device-settings.js", .method=HTTP_GET, .handler=h_devicesettingsjs },
        { .uri="/js/hmi-service.js", .method=HTTP_GET, .handler=h_hmiservicejs },
        { .uri="/widget.html",   .method=HTTP_GET, .handler=h_widget },
        { .uri="/js/widget.js",  .method=HTTP_GET, .handler=h_widgetjs },
        { .uri="/css/widget.css", .method=HTTP_GET, .handler=h_widgetcss },
        { .uri="/vendor/uPlot.iife.min.js", .method=HTTP_GET, .handler=h_uplotjs },
        { .uri="/vendor/uPlot.min.css",     .method=HTTP_GET, .handler=h_uplotcss },
        { .uri="/app.js",        .method=HTTP_GET, .handler=h_appjs },
        { .uri="/css/tokens.css",     .method=HTTP_GET, .handler=h_tokens },
        { .uri="/css/tokens.generated.css", .method=HTTP_GET, .handler=h_tokens_generated },
        { .uri="/css/components.css", .method=HTTP_GET, .handler=h_components },
        { .uri="/style.css",          .method=HTTP_GET, .handler=h_components },
        { .uri="/manifest.json", .method=HTTP_GET, .handler=h_manifest },
        { .uri="/sw.js",         .method=HTTP_GET, .handler=h_sw },
        { .uri="/offline.html",  .method=HTTP_GET, .handler=h_offline },
        { .uri="/icons/icon-192.png",          .method=HTTP_GET, .handler=h_icon192 },
        { .uri="/icons/icon-512.png",          .method=HTTP_GET, .handler=h_icon512 },
        { .uri="/icons/icon-maskable-512.png", .method=HTTP_GET, .handler=h_icon_maskable },
        { .uri="/icons/apple-touch-icon.png",  .method=HTTP_GET, .handler=h_apple_icon },
        { .uri="/apple-touch-icon.png",        .method=HTTP_GET, .handler=h_apple_icon },
        { .uri="/apple-touch-icon-precomposed.png", .method=HTTP_GET, .handler=h_apple_icon },
};

static void register_static(httpd_handle_t srv) {
    for (size_t i = 0; i < sizeof(s_static_uris)/sizeof(*s_static_uris); i++) {
        esp_err_t err = httpd_register_uri_handler(srv, &s_static_uris[i]);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "register %s failed: %s", s_static_uris[i].uri, esp_err_to_name(err));
    }
}

// Режим настройки: точка доступа провижининга или fallback-AP. Здесь HTTP
// работает без TLS: первое рукопожатие с самоподписанным сертификатом
// занимает секунды и отпугивает пользователя, а сам сертификат ещё не принят.
static bool setup_mode_active(void) {
    wifi_state_t st = wifi_prov_state();
    return st == WIFI_STATE_PROVISIONING || st == WIFI_STATE_FALLBACK_AP;
}

// Запросы, которыми телефон и ПК проверяют интернет. Отвечаем 302 на страницу
// настройки: так система сама открывает captive portal.
static const char *const s_captive_probes[] = {
    "/generate_204", "/gen_204", "/hotspot-detect.html",
    "/library/test/success.html", "/ncsi.txt", "/connecttest.txt",
    "/success.txt", "/canonical.html", "/redirect",
};

static bool is_captive_probe(const char *uri) {
    size_t n = strcspn(uri, "?");
    for (size_t i = 0; i < sizeof(s_captive_probes)/sizeof(*s_captive_probes); i++) {
        if (strlen(s_captive_probes[i]) == n && strncmp(s_captive_probes[i], uri, n) == 0)
            return true;
    }
    return false;
}

static esp_err_t h_captive_redirect(httpd_req_t *r) {
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, NULL, 0);
}

static bool s_http_redirect = false;

// Catch-all для HTTP. Вне настройки — редирект на HTTPS (или статика без него);
// в настройке — встроенная статика, captive-проверки и статика с LittleFS.
static esp_err_t h_http_fallback(httpd_req_t *r) {
    if (!setup_mode_active()) {
        return s_http_redirect ? h_https_redirect(r) : h_static(r);
    }
    if (is_captive_probe(r->uri)) return h_captive_redirect(r);
    char path[160];
    size_t n = strcspn(r->uri, "?");
    if (n == 0 || n >= sizeof(path)) return h_static(r);
    memcpy(path, r->uri, n);
    path[n] = '\0';
    for (size_t i = 0; i < sizeof(s_static_uris)/sizeof(*s_static_uris); i++) {
        if (s_static_uris[i].method == r->method && strcmp(s_static_uris[i].uri, path) == 0)
            return s_static_uris[i].handler(r);
    }
    return h_static(r);
}

// Сертификат нужен и по HTTP: его скачивают до того, как браузер начнёт
// доверять HTTPS. Поэтому регистрируется независимо от редиректа.
static void register_cert(httpd_handle_t srv) {
    httpd_uri_t u = { .uri="/cert.pem", .method=HTTP_GET, .handler=h_cert };
    esp_err_t err = httpd_register_uri_handler(srv, &u);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "register /cert.pem failed: %s", esp_err_to_name(err));
}

static void register_api(httpd_handle_t srv) {
    // Все обработчики /api/* проходят rate limit;
    // actuator_test_register() дополнительно требует сервисный режим.
    web_api_register(srv);
    web_push_register(srv);
    web_alice_register(srv);
    actuator_test_register(srv);
}

// ------------------------------------------------------------------
void web_start(void *arg) {
    (void)arg;

    if (!flags_get_by_key("wifi")) {
        vTaskDelete(NULL);
        return;
    }

    // В provisioning/AP mode web server тоже нужен (менеджер на 192.168.4.1).
    // Чтобы не конфликтовать с prov httpd на :80, отдаём handle через wifi_prov.
    while (wifi_prov_state() == WIFI_STATE_OFF) {
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    wd_register("web", 10000, false);
    rate_limit_init();

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    // Обработчиков стало больше (PWA + HTTPS-дубль), поэтому запас по слотам.
    // Сокеты: 4 HTTP + 3 HTTPS + Telegram/MQTT оставляют запас в LWIP (10).
    cfg.max_uri_handlers = 192;
    cfg.max_open_sockets = 4;
    // Обработчики JSON/API и статика в одной задаче httpd; 8 КБ было близко
    // к пределу, оставляем запас.
    cfg.stack_size = 12288;
    cfg.lru_purge_enable = true;
    // Браузер открывает несколько параллельных соединений: keep-alive
    // убирает повторные handshake/TCP-подключения при загрузке PWA.
    cfg.keep_alive_enable = true;
    cfg.keep_alive_idle = 15;
    cfg.keep_alive_interval = 2;
    cfg.keep_alive_count = 3;
    // Fallback "/*" (статика или 301 на HTTPS) требует wildcard-сопоставления:
    // при uri_match_fn == NULL ESP-IDF сравнивает URI точно и "/" даёт 404.
    cfg.uri_match_fn = httpd_uri_match_wildcard;

    // Провижининг останавливается чуть позже события подключения: порт 80
    // может быть занят ещё несколько секунд, поэтому повторяем попытку.
    esp_err_t srv_err = ESP_FAIL;
    for (int attempt = 0; attempt < 10 && srv_err != ESP_OK; attempt++) {
        srv_err = httpd_start(&s_srv, &cfg);
        if (srv_err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (srv_err != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed (free internal RAM %u B)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        wd_remove("web");
        vTaskDelete(NULL);
        return;
    }

    // Отдаём httpd handle provisioning manager'у, чтобы он не поднимал второй
    // httpd на :80 и наш менеджер был доступен в AP/provisioning mode.
    wifi_prov_set_httpd_handle(s_srv);

    // PWA требует HTTPS. Если сертификат/сервер не поднялись — работаем
    // только по HTTP: веб-интерфейс и API остаются доступны.
#if WEB_HTTPS_ENABLE
    if (https_server_start(&s_https) != ESP_OK) {
        s_https = NULL;
        ESP_LOGW(TAG, "HTTPS unavailable — PWA install disabled, HTTP only");
    }
#endif

    // Режим редиректа имеет смысл только при живом HTTPS.
    bool redirect = (WEB_HTTPS_REDIRECT != 0) && (s_https != NULL);

    // API и сертификат доступны по обоим протоколам всегда: иначе при
    // включённом редиректе сломались бы API-клиенты и установка сертификата.
    register_api(s_srv);
    register_cert(s_srv);

    if (!redirect) {
        register_static(s_srv);
    }

    if (s_https) {
        register_static(s_https);
        register_api(s_https);
        register_cert(s_https);

        httpd_uri_t fallback_tls = { .uri="/*", .method=HTTP_GET, .handler=h_static };
        httpd_register_uri_handler(s_https, &fallback_tls);
    }

    // Catch-all для HTTP — строго последним. При включённом редиректе
    // статика уходит на HTTPS, API остаётся на своих обработчиках.
    s_http_redirect = redirect;
    httpd_uri_t fallback = { .uri="/*", .method=HTTP_GET, .handler = h_http_fallback };
    httpd_register_uri_handler(s_srv, &fallback);

    ESP_LOGI(TAG, "Web server started (HTTP :80%s)",
             s_https ? ", HTTPS :443" : "");
    events_log(EVENT_INFO, "Web started%s", s_https ? " (HTTPS)" : "");

    while (1) {
        WD_FEED("web");
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void web_stop(void) {
#if WEB_HTTPS_ENABLE
    https_server_stop();
    s_https = NULL;
#endif
    if (s_srv) { httpd_stop(s_srv); s_srv = NULL; }
}

httpd_handle_t web_get_handle(void) { return s_srv; }
