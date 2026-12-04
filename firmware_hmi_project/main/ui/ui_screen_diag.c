#include "ui_screen_diag.h"

#include <stdio.h>

#include "esp_app_desc.h"

#include "hmi_can.h"
#include "hmi_storage.h"
#include "hmi_wifi_reserve.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

static lv_obj_t *s_can;
static lv_obj_t *s_ota;
static lv_obj_t *s_net;
static lv_obj_t *s_sd;

static const char *ota_state_name(uint8_t st)
{
    switch (st) {
    case 1: return "выполняется";
    case 2: return "готово";
    case 3: return "ошибка";
    default: return "ожидание";
    }
}

static void refresh(void)
{
    uint32_t rx_err = 0, frames = 0;
    uint16_t latency = 0;
    bool link = false;
    hmi_can_get_stats(&rx_err, &frames, &latency, &link);
    lv_label_set_text_fmt(s_can, "CAN: %s · кадров %lu · ошибок %lu · отклик %u мс",
                          link ? "есть" : "нет", (unsigned long)frames,
                          (unsigned long)rx_err, (unsigned)latency);

    uint8_t st = 0, pr = 0;
    hmi_can_get_ota(&st, &pr);
    uint8_t oerr = hmi_can_get_ota_error();
    lv_label_set_text_fmt(s_ota, "OTA: %s · %u %% · %s", ota_state_name(st),
                          (unsigned)pr, oerr ? "ошибка CRC/записи" : "ошибок нет");

    lv_label_set_text_fmt(s_net, "Wi-Fi резерв: %s",
                          hmi_wifi_reserve_connected() ? "подключён" : "нет связи");
    lv_label_set_text_fmt(s_sd, "SD-карта: %s", hmi_storage_sd_ready() ? "готова" : "нет");
}

static void on_refresh(lv_event_t *e)
{
    (void)e;
    refresh();
}

lv_obj_t *ui_screen_diag_create(lv_event_cb_t on_back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 16, 0);
    lv_obj_set_style_pad_gap(scr, 12, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B1118), 0);

    ui_fut_header(scr, "ДИАГНОСТИКА", "связь · OTA · SD");

    s_can = ui_fut_label(scr, "CAN: —", &cyr_18, lv_color_hex(0xE6EEF7));
    s_ota = ui_fut_label(scr, "OTA: —", &cyr_18, lv_color_hex(0xE6EEF7));
    s_net = ui_fut_label(scr, "Wi-Fi резерв: —", &cyr_18, lv_color_hex(0xE6EEF7));
    s_sd = ui_fut_label(scr, "SD-карта: —", &cyr_18, lv_color_hex(0xE6EEF7));

    char vbuf[64];
    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(vbuf, sizeof(vbuf), "Прошивка HMI: %s", app ? app->version : "?");
    ui_fut_label(scr, vbuf, &cyr_18, lv_color_hex(0x8FA3B8));

    uint8_t vmaj = 0, vmin = 0, vpat = 0;
    if (hmi_can_read_controller_version(&vmaj, &vmin, &vpat) == ESP_OK)
        snprintf(vbuf, sizeof(vbuf), "Прошивка контроллера: %u.%u.%u",
                 (unsigned)vmaj, (unsigned)vmin, (unsigned)vpat);
    else
        snprintf(vbuf, sizeof(vbuf), "Прошивка контроллера: нет ответа");
    ui_fut_label(scr, vbuf, &cyr_18, lv_color_hex(0x8FA3B8));

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 60);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);

    struct { const char *txt; lv_event_cb_t cb; uint32_t color; } acts[] = {
        {"ОБНОВИТЬ", on_refresh, 0x2A6E3B},
        {"НАЗАД", on_back, 0x2A3B4C},
    };
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        lv_obj_t *b = lv_btn_create(row);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 52);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].color), 0);
        if (acts[i].cb) lv_obj_add_event_cb(b, acts[i].cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, acts[i].txt);
        lv_obj_set_style_text_font(l, &cyr_18, 0);
        lv_obj_center(l);
    }

    refresh();
    lv_scr_load(scr);
    return scr;
}
