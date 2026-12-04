#include "ui_screen_net.h"

#include "ui_screen_diag.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hmi_can.h"
#include "hmi_link_cfg.h"
#include "hmi_wifi_reserve.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

static lv_obj_t *s_host;
static lv_obj_t *s_port;
static lv_obj_t *s_ssid;
static lv_obj_t *s_pass;
static lv_obj_t *s_status;
static lv_obj_t *s_kb;
static lv_event_cb_t s_back;

static void on_focus(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target(e);
    lv_keyboard_set_textarea(s_kb, ta);
}

static lv_obj_t *make_field(lv_obj_t *parent, const char *label, const char *def, bool password)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 56);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    lv_obj_t *l = lv_label_create(row);
    lv_label_set_text(l, label);
    lv_obj_set_style_text_font(l, &cyr_16, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x8FA3B8), 0);
    lv_obj_set_width(l, 150);

    lv_obj_t *ta = lv_textarea_create(row);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_text(ta, def ? def : "");
    if (password) lv_textarea_set_password_mode(ta, true);
    lv_obj_set_height(ta, 44);
    lv_obj_set_flex_grow(ta, 1);
    lv_obj_set_style_text_font(ta, &cyr_16, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(0x15202B), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(0xE6EEF7), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(0x2A3B4C), 0);
    lv_obj_add_event_cb(ta, on_focus, LV_EVENT_FOCUSED, NULL);
    return ta;
}

static bool host_ok(const char *h)
{
    if (!h || !h[0]) return false;
    bool numeric = true;
    for (const char *p = h; *p; p++) {
        if (!isdigit((unsigned char)*p) && *p != '.') { numeric = false; break; }
    }
    if (numeric) {
        int a, b, c, d;
        char tail;
        if (sscanf(h, "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) != 4) return false;
        return a >= 0 && a <= 255 && b >= 0 && b <= 255 &&
               c >= 0 && c <= 255 && d >= 0 && d <= 255;
    }
    for (const char *p = h; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') return false;
    }
    return true;
}

static void on_save(lv_event_t *e)
{
    (void)e;
    const hmi_link_cfg_t *old = hmi_link_cfg_get();
    hmi_link_cfg_t cfg = *old;
    const char *host = lv_textarea_get_text(s_host);
    const char *porttxt = lv_textarea_get_text(s_port);
    if (!host_ok(host)) {
        lv_label_set_text(s_status, "Неверный IP/хост");
        return;
    }
    char *end = NULL;
    long port = strtol(porttxt, &end, 10);
    if (!porttxt[0] || !end || *end || port <= 0 || port > 65535) {
        lv_label_set_text(s_status, "Неверный порт (1..65535)");
        return;
    }
    strncpy(cfg.host, host, sizeof(cfg.host) - 1);
    cfg.host[sizeof(cfg.host) - 1] = '\0';
    cfg.port = (uint16_t)port;
    strncpy(cfg.ssid, lv_textarea_get_text(s_ssid), sizeof(cfg.ssid) - 1);
    cfg.ssid[sizeof(cfg.ssid) - 1] = '\0';
    strncpy(cfg.pass, lv_textarea_get_text(s_pass), sizeof(cfg.pass) - 1);
    cfg.pass[sizeof(cfg.pass) - 1] = '\0';

    esp_err_t err = hmi_link_cfg_save(&cfg);
    if (err == ESP_OK) {
        hmi_wifi_reserve_stop();
        hmi_wifi_reserve_init(cfg.host, cfg.port);
        char json[128];
        snprintf(json, sizeof(json), "{\"cmd\":\"wifi_config\",\"field\":0,\"value\":\"%s\"}", cfg.ssid);
        hmi_can_enqueue_cmd(json);
        snprintf(json, sizeof(json), "{\"cmd\":\"wifi_config\",\"field\":1,\"value\":\"%s\"}", cfg.pass);
        hmi_can_enqueue_cmd(json);
        snprintf(json, sizeof(json), "{\"cmd\":\"wifi_config\",\"field\":2,\"value\":\"%s\"}", cfg.host);
        hmi_can_enqueue_cmd(json);
        char pbuf[8];
        snprintf(pbuf, sizeof(pbuf), "%u", (unsigned)cfg.port);
        snprintf(json, sizeof(json), "{\"cmd\":\"wifi_config\",\"field\":3,\"value\":\"%s\"}", pbuf);
        hmi_can_enqueue_cmd(json);
        lv_label_set_text(s_status, "Сохранено, переподключение...");
    } else {
        lv_label_set_text(s_status, "Ошибка сохранения");
    }
}

static void on_diag(lv_event_t *e)
{
    (void)e;
    ui_screen_diag_create(s_back);
}

static void on_check(lv_event_t *e)
{
    (void)e;
    hmi_can_enqueue_cmd("{\"cmd\":\"ping\"}");
    esp_err_t we = hmi_can_wifi_ping(300);
    lv_label_set_text(s_status, we == ESP_OK ? "CAN: ping · Wi-Fi: PONG" : "CAN: ping · Wi-Fi: нет ответа");
}

lv_obj_t *ui_screen_net_create(lv_event_cb_t on_back)
{
    s_back = on_back;
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 10, 0);
    lv_obj_set_style_pad_gap(scr, 4, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "НАСТРОЙКИ СЕТИ", "IP · порт · Wi-Fi");

    char portbuf[8];
    snprintf(portbuf, sizeof(portbuf), "%u", (unsigned)cfg->port);
    s_host = make_field(scr, "IP контроллера", cfg->host, false);
    s_port = make_field(scr, "Порт", portbuf, false);
    s_ssid = make_field(scr, "SSID", cfg->ssid, false);
    s_pass = make_field(scr, "Пароль", cfg->pass, true);

    s_status = ui_fut_label(scr, "Готово", &cyr_16, lv_color_hex(0x8FA3B8));

    s_kb = lv_keyboard_create(scr);
    lv_obj_set_size(s_kb, LV_PCT(100), 150);
    lv_obj_set_style_text_font(s_kb, &cyr_16, 0);

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 48);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"СОХРАНИТЬ", on_save, 0x0E6E8C},
        {"ПРОВЕРИТЬ", on_check, 0x2A6E3B},
        {"ДИАГ", on_diag, 0x3B4C6E},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 42);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_16, 0);
        lv_obj_center(l);
    }

    lv_scr_load(scr);
    return scr;
}