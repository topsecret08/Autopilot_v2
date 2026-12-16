#include "wifi_prov.h"
#include "config.h"

#include "core/events.h"
#include "core/mem_attr.h"
#include "core/watchdog.h"
#include "net/captive_dns.h"
#include "net/mdns_service.h"
#include "web/telegram_notify.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "wifi_provisioning/manager.h"
#include "wifi_provisioning/scheme_softap.h"
#include "wifi_provisioning/wifi_config.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "WIFI";

#define CONNECTED_BIT BIT0

static EventGroupHandle_t s_net_eg;
static volatile wifi_state_t s_state = WIFI_STATE_OFF;
static volatile bool s_prov_running = false;
static bool s_prov_ready = false;
static bool s_ap_netif_ready = false;
static volatile bool s_need_prov = false;
static httpd_handle_t s_ext_httpd = NULL;

#define SCAN_MAX_APS 12
static volatile bool s_scan_busy = false;
static volatile bool s_scan_pending = false;
// Задержка перед выключением AP: HTTP-ответ должен дойти до PWA, подключённой
// к setup AP. Значение в секундах (тик задачи wifi_prov_task).
static volatile int s_manual_connect_countdown = 0;
static char s_scan_results[1024] = "{\"scanning\":false,\"networks\":[]}";

static void collect_scan_results(void);
static void append_json_string(char *buf, size_t cap, size_t *pos,
                               const char *src, size_t len);

void wifi_prov_set_httpd_handle(httpd_handle_t handle) {
    s_ext_httpd = handle;
}

static void set_state(wifi_state_t st) {
    if (s_state == st) return;
    s_state = st;
    ESP_LOGI(TAG, "state -> %s", wifi_prov_state_name());
}

const char *wifi_prov_state_name(void) {
    switch (s_state) {
    case WIFI_STATE_CONNECTING:   return "connecting";
    case WIFI_STATE_CONNECTED:    return "connected";
    case WIFI_STATE_PROVISIONING: return "provisioning";
    case WIFI_STATE_FALLBACK_AP:  return "fallback-ap";
    default:                      return "off";
    }
}

wifi_state_t wifi_prov_state(void) { return s_state; }
bool wifi_prov_is_connected(void) { return s_state == WIFI_STATE_CONNECTED; }

/* ------------------------------------------------------------------ */

static void append_json_string(char *buf, size_t cap, size_t *pos,
                               const char *src, size_t len) {
    for (size_t i = 0; i < len && *pos + 8 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            buf[(*pos)++] = '\\';
            buf[(*pos)++] = (char)c;
        } else if (c < 0x20 || c == 0x7f) {
            buf[(*pos)++] = '?';
        } else {
            buf[(*pos)++] = (char)c;
        }
    }
}

static void collect_scan_results(void) {
    // WIFI_EVENT_SCAN_DONE выполняется в задаче sys_evt, у которой всего
    // 2304 Б стека. APS и строковый буфер раньше жили на стеке и переполняли
    // его (~2.7 КБ) при первом же сканировании. Держим их в статике.
    static LARGE_BSS_ATTR wifi_ap_record_t aps[SCAN_MAX_APS];
    static LARGE_BSS_ATTR char out[1024];

    uint16_t total = 0;
    uint16_t count = 0;
    esp_err_t err = esp_wifi_scan_get_ap_num(&total);
    if (err == ESP_OK && total > 0) {
        count = (total > SCAN_MAX_APS) ? SCAN_MAX_APS : total;
        err = esp_wifi_scan_get_ap_records(&count, aps);
    }

    size_t pos = 0;
    if (err != ESP_OK) {
        pos += (size_t)snprintf(out + pos, sizeof(out) - pos,
                                "{\"scanning\":false,\"error\":\"%s\",\"networks\":[]}",
                                esp_err_to_name(err));
    } else {
        pos += (size_t)snprintf(out + pos, sizeof(out) - pos,
                                "{\"scanning\":false,\"count\":%u,\"networks\":[",
                                (unsigned)total);
        for (uint16_t i = 0; i < count && pos + 96 < sizeof(out); i++) {
            if (i) out[pos++] = ',';
            out[pos++] = '{';
            pos += (size_t)snprintf(out + pos, sizeof(out) - pos, "\"ssid\":\"");
            size_t ssid_len = strnlen((const char *)aps[i].ssid,
                                      sizeof(aps[i].ssid));
            append_json_string(out, sizeof(out), &pos,
                               (const char *)aps[i].ssid, ssid_len);
            pos += (size_t)snprintf(out + pos, sizeof(out) - pos,
                                    "\",\"rssi\":%d,\"channel\":%u,\"auth\":%u}",
                                    aps[i].rssi, (unsigned)aps[i].primary,
                                    (unsigned)aps[i].authmode);
        }
        pos += (size_t)snprintf(out + pos, sizeof(out) - pos, "]}");
    }
    snprintf(s_scan_results, sizeof(s_scan_results), "%s", out);
    bool was_connected = s_state == WIFI_STATE_CONNECTED;
    bool link_alive = (xEventGroupGetBits(s_net_eg) & CONNECTED_BIT) != 0;
    bool need_reconnect = s_scan_busy &&
        (s_state == WIFI_STATE_CONNECTING || (was_connected && !link_alive));
    s_scan_busy = false;
    if (need_reconnect) {
        set_state(WIFI_STATE_CONNECTING);
        xEventGroupClearBits(s_net_eg, CONNECTED_BIT);
        esp_wifi_connect();
    } else if (was_connected && link_alive) {
        // Фоновый скан не должен переводить живое соединение в CONNECTING.
        set_state(WIFI_STATE_CONNECTED);
    }
}

/* ------------------------------------------------------------------ */

static void sta_event_handler(void *arg, esp_event_base_t base,
                              int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            esp_wifi_connect();
            break;
        case WIFI_EVENT_SCAN_DONE:
            collect_scan_results();
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *e = data;
            ESP_LOGW(TAG, "STA disconnected (reason %d)", e ? e->reason : -1);
            if (!s_prov_running) {
                xEventGroupClearBits(s_net_eg, CONNECTED_BIT);
                if (s_state == WIFI_STATE_CONNECTED)
                    set_state(WIFI_STATE_CONNECTING);
                if (!s_scan_busy) {
                    set_state(WIFI_STATE_CONNECTING);
                    esp_wifi_connect();   /* авто-переподключение */
                }
            }
            break;
        }
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "got IP: " IPSTR, IP2STR(&e->ip_info.ip));
        set_state(WIFI_STATE_CONNECTED);
        xEventGroupSetBits(s_net_eg, CONNECTED_BIT);
        events_log(EVENT_NETWORK, "Wi-Fi connected: " IPSTR, IP2STR(&e->ip_info.ip));
    }
}

static void prov_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data) {
    (void)arg;
    if (base != WIFI_PROV_EVENT) return;

    switch (id) {
    case WIFI_PROV_START:
        ESP_LOGI(TAG, "provisioning started, AP '%s'", PROV_AP_SSID);
        set_state(WIFI_STATE_PROVISIONING);
        events_log(EVENT_NETWORK, "Wi-Fi provisioning started (AP %s)", PROV_AP_SSID);
        break;
    case WIFI_PROV_CRED_RECV:
        ESP_LOGI(TAG, "credentials received");
        break;
    case WIFI_PROV_CRED_FAIL: {
        wifi_prov_sta_fail_reason_t reason = WIFI_PROV_STA_AP_NOT_FOUND;
        if (data) reason = *(wifi_prov_sta_fail_reason_t *)data;
        ESP_LOGE(TAG, "provisioning failed: %s",
                 (reason == WIFI_PROV_STA_AUTH_ERROR) ? "auth" : "AP not found");
        events_log(EVENT_WARNING, "Wi-Fi provisioning failed");
        break;
    }
    case WIFI_PROV_CRED_SUCCESS:
        ESP_LOGI(TAG, "provisioning success, credentials stored");
        events_log(EVENT_NETWORK, "Wi-Fi credentials accepted");
        /* stop_provisioning() вызывается из задачи (менеджер активен) */
        break;
    case WIFI_PROV_END:
        s_prov_running = false;
        ESP_LOGI(TAG, "provisioning ended");
        events_log(EVENT_NETWORK, "Wi-Fi provisioning ended");
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */

static bool credentials_stored(void) {
    bool provisioned = false;
    if (!s_prov_ready) return false;
    wifi_prov_mgr_is_provisioned(&provisioned);
    return provisioned;
}

// SoftAP обязан быть закрыт паролем PoP ещё до старта Wi-Fi: между
// esp_wifi_start() и wifi_prov_mgr_start_provisioning() AP иначе вещает
// открытым с дефолтным SSID драйвера.
static void apply_prov_ap_config(void) {
    wifi_config_t ap = {0};
    strlcpy((char *)ap.ap.ssid, PROV_AP_SSID, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(PROV_AP_SSID);
    ap.ap.max_connection = 2;
    ap.ap.pmf_cfg.required = false;
#if PROV_POP_SECRET
    strlcpy((char *)ap.ap.password, PROV_POP_TEXT, sizeof(ap.ap.password));
    ap.ap.authmode = (strlen(PROV_POP_TEXT) >= 8) ? WIFI_AUTH_WPA2_PSK
                                                  : WIFI_AUTH_OPEN;
#else
    ap.ap.authmode = WIFI_AUTH_OPEN;
#endif
    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AP config failed: %s", esp_err_to_name(err));
    }
}

static esp_err_t start_provisioning(void) {
    if (!s_prov_ready) return ESP_ERR_INVALID_STATE;
    if (s_prov_running) return ESP_OK;

    // SoftAP-схема требует AP-netif; при fallback после неудачного STA его
    // ещё нет. Создаём один раз, чтобы не плодить netif-объекты.
    if (!s_ap_netif_ready) {
        if (!esp_netif_create_default_wifi_ap()) {
            ESP_LOGE(TAG, "AP netif create failed");
            return ESP_FAIL;
        }
        s_ap_netif_ready = true;
    }
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    apply_prov_ap_config();
    esp_wifi_start();   /* ESP_ERR_INVALID_STATE, если уже запущен — норма */

    s_prov_running = true;
    set_state(WIFI_STATE_PROVISIONING);

    // Используем внешний httpd (наш web server), чтобы не конфликтовать на :80.
    if (s_ext_httpd) {
        // ESP-IDF 5.3.2 protocomm_httpd expects data.handle to be a pointer to
        // httpd_handle_t storage, but wifi_prov_scheme_softap_set_httpd_handle()
        // forwards the value as-is. Pass &s_ext_httpd so deref yields the handle.
        wifi_prov_scheme_softap_set_httpd_handle((void *)&s_ext_httpd);
        ESP_LOGI(TAG, "provisioning using external httpd handle");
    } else {
        ESP_LOGW(TAG, "no external httpd handle; provisioning may conflict on :80");
    }

    const char *pop = PROV_POP_SECRET ? PROV_POP_TEXT : NULL;
    esp_err_t err = wifi_prov_mgr_start_provisioning(
        PROV_POP_SECRET ? WIFI_PROV_SECURITY_1 : WIFI_PROV_SECURITY_0,
        pop, PROV_AP_SSID, NULL);
    if (err != ESP_OK) {
        s_prov_running = false;
        ESP_LOGE(TAG, "start_provisioning failed: %s", esp_err_to_name(err));
    } else {
        s_need_prov = false;
    }
    return err;
}

esp_err_t wifi_prov_start(void) { return start_provisioning(); }

esp_err_t wifi_prov_apply_credentials(const char *ssid, const char *pass) {
    if (!ssid || !ssid[0] || strlen(ssid) > 31) return ESP_ERR_INVALID_ARG;
    if (pass && strlen(pass) > 63) return ESP_ERR_INVALID_ARG;

    wifi_config_t cfg = {0};
    snprintf((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), "%s", ssid);
    if (pass) {
        snprintf((char *)cfg.sta.password, sizeof(cfg.sta.password), "%s", pass);
    }
    cfg.sta.threshold.authmode = (pass && pass[0])
                                     ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "manual credentials write failed: %s", esp_err_to_name(err));
        return err;
    }

    // AP выключаем из задачи wifi_prov_task с задержкой: иначе PWA, подключённая
    // к setup AP, не получит HTTP-ответ с результатом.
    s_need_prov = false;
    s_manual_connect_countdown = 2;
    set_state(WIFI_STATE_CONNECTING);
    if (s_net_eg) xEventGroupClearBits(s_net_eg, CONNECTED_BIT);

    ESP_LOGI(TAG, "manual credentials written for '%s' (STA switch in 2s)", ssid);
    events_log(EVENT_INFO, "Wi-Fi credentials applied for '%s' (no reboot)", ssid);
    return ESP_OK;
}

static esp_err_t wifi_scan_begin(void) {
    wifi_scan_config_t cfg = {
        .channel = 0,
        .show_hidden = false,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        /* Короткий фоновый скан: реже уходим с канала AP и быстрее
         * возвращаемся на домашний канал, чтобы не терять beacons. */
        .scan_time.active.min = 50,
        .scan_time.active.max = 100,
        .home_chan_dwell_time = 30,
    };
    snprintf(s_scan_results, sizeof(s_scan_results),
             "{\"scanning\":true,\"networks\":[]}");
    s_scan_busy = true;
    esp_err_t err = esp_wifi_scan_start(&cfg, false);
    if (err != ESP_OK) {
        s_scan_busy = false;
        snprintf(s_scan_results, sizeof(s_scan_results),
                 "{\"scanning\":false,\"error\":\"%s\",\"networks\":[]}",
                 esp_err_to_name(err));
    }
    return err;
}

esp_err_t wifi_prov_scan_start(void) {
    if (s_scan_busy || s_scan_pending) return ESP_ERR_INVALID_STATE;
    if (s_state == WIFI_STATE_OFF) return ESP_ERR_INVALID_STATE;

    wifi_mode_t mode = WIFI_MODE_NULL;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (err != ESP_OK) return err;
    if (mode == WIFI_MODE_NULL) return ESP_ERR_INVALID_STATE;

    /* Пока STA подключается, esp_wifi_scan_start возвращает ESP_ERR_WIFI_STATE.
     * Не отключаем STA ради скана: откладываем до завершения подключения. */
    if (s_state == WIFI_STATE_CONNECTING) {
        s_scan_pending = true;
        snprintf(s_scan_results, sizeof(s_scan_results),
                 "{\"scanning\":true,\"networks\":[]}");
        return ESP_OK;
    }

    err = wifi_scan_begin();
    if (err == ESP_ERR_WIFI_STATE) {
        // Гонка между статусом и драйвером: повторим из wifi_prov_task.
        s_scan_pending = true;
        snprintf(s_scan_results, sizeof(s_scan_results),
                 "{\"scanning\":true,\"networks\":[]}");
        return ESP_OK;
    }
    return err;
}

const char *wifi_prov_scan_json(void) { return s_scan_results; }

esp_err_t wifi_prov_reset(void) {
    ESP_LOGW(TAG, "forgetting Wi-Fi credentials");
    events_log(EVENT_WARNING, "Wi-Fi credentials reset");
    if (s_prov_running) wifi_prov_mgr_stop_provisioning();
    esp_wifi_restore();
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
    return ESP_OK;
}

static void start_sta(void) {
    s_state = WIFI_STATE_OFF;
    set_state(WIFI_STATE_CONNECTING);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();          /* WIFI_EVENT_STA_START → esp_wifi_connect() */
}

esp_err_t wifi_prov_init(void) {
    s_net_eg = xEventGroupCreate();
    if (!s_net_eg) return ESP_ERR_NO_MEM;

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wc);
    if (err != ESP_OK) return err;

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, sta_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, sta_event_handler, NULL);
    esp_event_handler_register(WIFI_PROV_EVENT, ESP_EVENT_ANY_ID,
                               prov_event_handler, NULL);

    wifi_prov_mgr_config_t cfg = {
        .scheme = wifi_prov_scheme_softap,
        .scheme_event_handler = WIFI_PROV_EVENT_HANDLER_NONE,
    };
    err = wifi_prov_mgr_init(cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "prov_mgr_init failed: %s — работаем без provisioning",
                 esp_err_to_name(err));
    } else {
        s_prov_ready = true;
    }

    if (s_prov_ready && credentials_stored()) {
        esp_netif_create_default_wifi_sta();
        start_sta();
        ESP_LOGI(TAG, "credentials present, connecting as STA");
    } else {
        esp_netif_create_default_wifi_sta();
        // Поднимаем AP сразу, чтобы пользователь мог подключиться к 192.168.4.1.
        // Провижининг-менеджер стартуем позже, когда web server отдаст httpd handle,
        // иначе prov httpd конфликтует с нашим web server на порту 80.
        if (!s_ap_netif_ready) {
            if (esp_netif_create_default_wifi_ap()) {
                s_ap_netif_ready = true;
            } else {
                ESP_LOGE(TAG, "AP netif create failed");
            }
        }
        esp_wifi_set_mode(WIFI_MODE_APSTA);
        apply_prov_ap_config();
        esp_wifi_start();
        set_state(WIFI_STATE_PROVISIONING);
        s_need_prov = true;
        ESP_LOGW(TAG, "no credentials -> provisioning AP '%s' (waiting web httpd)", PROV_AP_SSID);
    }

    captive_dns_init();
    events_log(EVENT_INFO, "Wi-Fi manager ready (%s)",
               s_prov_ready ? "provisioning available" : "STA only");
    return ESP_OK;
}

const char *wifi_prov_status_json(void) {
    static LARGE_BSS_ATTR char out[384];
    char ip[20] = "-";
    char ssid[96] = "";
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (n) {
        esp_netif_ip_info_t info;
        if (esp_netif_get_ip_info(n, &info) == ESP_OK)
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&info.ip));
    }
    wifi_config_t cfg = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK) {
        size_t pos = 0;
        append_json_string(ssid, sizeof(ssid), &pos,
                           (const char *)cfg.sta.ssid,
                           strnlen((const char *)cfg.sta.ssid,
                                   sizeof(cfg.sta.ssid)));
    }
    snprintf(out, sizeof(out),
             "{\"state\":\"%s\",\"ip\":\"%s\",\"connected\":%d,\"ssid\":\"%s\","
             "\"ap_ssid\":\"%s\",\"version\":\"%s\"}",
             wifi_prov_state_name(), ip, wifi_prov_is_connected() ? 1 : 0,
             ssid, PROV_AP_SSID, FW_VERSION);
    return out;
}

/* ------------------------------------------------------------------ */
/* Задача: fallback AP через 60 с, остановка провижининга, mDNS        */
/* ------------------------------------------------------------------ */
void wifi_prov_task(void *arg) {
    (void)arg;
    wd_register("wifi_mgr", 10000, false);

    int64_t connecting_since = 0;
    bool mdns_done = false;
    bool fallback_done = false;
    int prov_wait_ticks = 0;

    while (1) {
        WD_FEED("wifi_mgr");

        if (s_scan_pending && !s_scan_busy &&
            s_state != WIFI_STATE_CONNECTING && s_state != WIFI_STATE_OFF) {
            s_scan_pending = false;
            esp_err_t scan_err = wifi_scan_begin();
            if (scan_err == ESP_ERR_WIFI_STATE && s_state == WIFI_STATE_CONNECTING)
                s_scan_pending = true;
            else if (scan_err != ESP_OK)
                ESP_LOGW(TAG, "deferred scan failed: %s", esp_err_to_name(scan_err));
        }

        if (s_manual_connect_countdown > 0) {
            s_manual_connect_countdown--;
            connecting_since = 0;
            fallback_done = false;
            if (s_manual_connect_countdown == 0) {
                if (s_prov_running) wifi_prov_mgr_stop_provisioning();
                wifi_mode_t mode = WIFI_MODE_NULL;
                if (esp_wifi_get_mode(&mode) == ESP_OK && mode != WIFI_MODE_STA) {
                    esp_err_t mode_err = esp_wifi_set_mode(WIFI_MODE_STA);
                    if (mode_err != ESP_OK) {
                        ESP_LOGE(TAG, "STA mode switch failed: %s",
                                 esp_err_to_name(mode_err));
                    }
                }
                esp_wifi_disconnect();   // no-op, если STA не подключён
                esp_err_t connect_err = esp_wifi_connect();
                if (connect_err != ESP_OK && connect_err != ESP_ERR_WIFI_STATE) {
                    ESP_LOGE(TAG, "manual connect failed: %s",
                             esp_err_to_name(connect_err));
                }
                ESP_LOGI(TAG, "STA switched after manual credentials apply");
            }
        }

        // Отложенный запуск provisioning: ждём httpd handle от web server,
        // чтобы не конфликтовать на порту 80. Fallback - через ~30с.
        if (s_need_prov && !s_prov_running && s_prov_ready) {
            if (s_ext_httpd || prov_wait_ticks >= 30) {
                if (!s_ext_httpd) {
                    ESP_LOGW(TAG, "starting provisioning without external httpd handle");
                }
                start_provisioning();
            } else {
                prov_wait_ticks++;
            }
        }

        /* успех провижининга: остановить AP, перейти в STA */
        if (s_prov_running && credentials_stored() && wifi_prov_is_connected()) {
            wifi_prov_mgr_stop_provisioning();
            s_prov_running = false;
            ESP_LOGI(TAG, "provisioning stopped, STA connected");
            telegram_notify_alert("ИНФО", "Устройство подключено к Wi-Fi");
        }

        if (s_state == WIFI_STATE_CONNECTING) {
            if (connecting_since == 0) connecting_since = esp_timer_get_time();
            if (!fallback_done &&
                esp_timer_get_time() - connecting_since >
                    (int64_t)WIFI_STA_CONNECT_TIMEOUT_MS * 1000LL) {
                fallback_done = true;
                connecting_since = 0;
                set_state(WIFI_STATE_FALLBACK_AP);
                start_provisioning();
                ESP_LOGW(TAG, "STA timeout: provisioning AP enabled");
                telegram_notify_alert("ВНИМАНИЕ",
                                      "Wi-Fi: нет подключения за 60 с, включена точка доступа");
            }
        } else if (s_state == WIFI_STATE_CONNECTED) {
            connecting_since = 0;
            fallback_done = false;
        }

        if (wifi_prov_is_connected()) {
            if (!mdns_done && mdns_service_start() == ESP_OK) {
                mdns_done = true;
            }
        } else {
            // После переподключения даём сервису шанс пересоздать сокет,
            // если предыдущая попытка не удалась.
            mdns_done = false;
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
