/*
 * Automatika HMI — Waveshare ESP32-S3-Touch-LCD-7
 * LVGL 8.3 + RGB 800x480 + GT911 + CAN/TWAI master (500 kbps, 200 ms poll).
 * Direct LVGL port (no esp_lvgl_adapter) for ESP-IDF 5.3.2 compatibility.
 */

#include <assert.h>

#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "lvgl.h"

#include "waveshare_rgb_lcd_port.h"

#include "hmi_proto.h"
#include "hmi_can.h"
#include "hmi_storage.h"
#include "hmi_data_store.h"
#include "hmi_data_service.h"
#include "hmi_wifi.h"
#include "hmi_telemetry.h"
#include "hmi_link_cfg.h"
#include "hmi_wifi_reserve.h"

#include "ai/page_predictor.h"
#include "ui_generated.h"
#include "ui_gen_content.h"
#include "ui_custom_layout.h"
#include "ui_docs.h"
#include "ui_gestures.h"
#include "ui_nav.h"

static const char *TAG = "hmi_main";

static SemaphoreHandle_t s_lvgl_mux;
static SemaphoreHandle_t s_ui_ready;   /* given once panel, LVGL drivers and tick exist */
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_touch;
static uint32_t s_flush_bands;         /* flush calls (bands) since last heartbeat */
static uint32_t s_flush_us;            /* total time spent in flush_cb */

static void log_internal_heap(const char *step)
{
    ESP_LOGI(TAG, "%s: internal free=%u largest=%u psram free=%u", step,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static bool lvgl_lock(int timeout_ms)
{
    if (!s_lvgl_mux) return false;
    TickType_t ticks = (timeout_ms < 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTakeRecursive(s_lvgl_mux, ticks) == pdTRUE;
}

static void lvgl_unlock(void)
{
    if (s_lvgl_mux) xSemaphoreGiveRecursive(s_lvgl_mux);
}

/* Direct mode: color_map is one of the panel's own frame buffers, so the RGB
 * driver only switches the displayed buffer (no copy). The switch happens at
 * the next VSYNC, so the buffer is free as soon as draw_bitmap() returns and
 * flush_ready() can be given right away - the same thing esp_lvgl_port does
 * for RGB panels. */
static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    esp_lcd_panel_handle_t panel = (esp_lcd_panel_handle_t)drv->user_data;
    int x1 = area->x1, y1 = area->y1, x2 = area->x2 + 1, y2 = area->y2 + 1;
    int64_t t0 = esp_timer_get_time();
    esp_lcd_panel_draw_bitmap(panel, x1, y1, x2, y2, color_map);
    s_flush_us += (uint32_t)(esp_timer_get_time() - t0);
    s_flush_bands++;
    lv_disp_flush_ready(drv);
}

static void lvgl_touch_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    esp_lcd_touch_handle_t touch = (esp_lcd_touch_handle_t)drv->user_data;
    esp_lcd_touch_point_data_t pt[1];
    uint8_t count = 0;

    esp_lcd_touch_read_data(touch);
    esp_err_t err = esp_lcd_touch_get_data(touch, pt, &count, 1);
    if (err == ESP_OK && count > 0) {
        data->state = LV_INDEV_STATE_PRESSED;
        data->point.x = pt[0].x;
        data->point.y = pt[0].y;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static void lvgl_tick_cb(void *arg)
{
    (void)arg;
    lv_tick_inc(2);
}

/* Показать экран по цели навигации. Вызывается из ui_nav_show/back/forward,
 * поэтому стек истории и фактическая загрузка экрана всегда согласованы. */
static void nav_show(ui_target_t t)
{
    if (!lvgl_lock(-1)) return;

    ui_custom_layout_delete_popup();

    lv_obj_t *old = lv_scr_act();
    switch (t.kind) {
    case UI_TARGET_CALC:
        ui_docs_calc_file_create((int)t.id);
        break;
    case UI_TARGET_CUSTOM: {
        lv_obj_t *s = (t.id == 0xFE)
            ? ui_custom_layout_create_named(ui_custom_layout_pending(), 0)
            : ui_custom_layout_create((int)t.id);
        if (!s) {
            ESP_LOGW(TAG, "custom screen unavailable, fallback to dashboard");
            ui_gen_screen_create(ui_state_start_screen(), NULL);
        }
        break;
    }
    case UI_TARGET_GEN:
    default:
        ui_state_note_screen((ui_gen_screen_t)t.id);
        ui_gen_screen_create((ui_gen_screen_t)t.id, NULL);
        break;
    }

    if (old && old != lv_scr_act()) lv_obj_del_async(old);
    ui_gestures_attach(lv_scr_act());
    lvgl_unlock();
}

static void hmi_ui_tick_cb(lv_timer_t *timer)
{
    (void)timer;
    ui_gen_clock_tick();
    hmi_telemetry_apply_ui();
}

/* UI is built here, not in app_main: LVGL rendering of an 800x480 frame blocks
 * for ~0.8 s on a bounce-buffer RGB panel, and app_main has a small stack.
 * Building the first screen inside the LVGL task also keeps the boot log in
 * order: "HMI ready" is printed before any UI work starts. */
static void lvgl_task(void *arg)
{
    (void)arg;

    /* The task is created early in boot, while internal RAM is still one big
     * block; the semaphore holds the UI back until the RGB panel, LVGL display
     * driver and tick timer exist. */
    xSemaphoreTake(s_ui_ready, portMAX_DELAY);
    log_internal_heap("ui: task start");

    ESP_LOGI(TAG, "ui: create overlays");
    if (lvgl_lock(-1)) {
        ui_gen_init_overlays();
        ui_gen_screen_t start = ui_state_start_screen();
        int cmode = ui_custom_layout_start_mode();
        ESP_LOGI(TAG, "ui: restore %s %d", cmode >= 0 ? "custom mode" : "screen",
                 cmode >= 0 ? cmode : (int)start);
        ui_nav_bind(nav_show);
        if (cmode >= 0)
            ui_nav_reset((ui_target_t){ UI_TARGET_CUSTOM, (uint16_t)cmode });
        else
            ui_nav_reset((ui_target_t){ UI_TARGET_GEN, (uint16_t)start });
        ui_gestures_init();
        lv_timer_create(hmi_ui_tick_cb, HMI_POLL_MS, NULL);
        lvgl_unlock();
        ESP_LOGI(TAG, "ui: main screen created");
    } else {
        ESP_LOGE(TAG, "ui: LVGL lock failed, UI not created");
    }

    uint32_t hb_ms = 0;
    uint32_t hb_max_us = 0;
    uint32_t hb_sum_us = 0;
    uint32_t hb_loops = 0;
    uint32_t hb_bands0 = s_flush_bands;
    while (1) {
        uint32_t wait = 20;
        if (lvgl_lock(-1)) {
            int64_t t0 = esp_timer_get_time();
            uint32_t ms = lv_timer_handler();
            uint32_t dt = (uint32_t)(esp_timer_get_time() - t0);
            lvgl_unlock();
            if (dt > hb_max_us) hb_max_us = dt;
            hb_sum_us += dt;
            hb_loops++;
            if (ms < 1) ms = 1;
            if (ms > 20) ms = 20;
            wait = ms;
        }
        vTaskDelay(pdMS_TO_TICKS(wait));

        hb_ms += wait;
        if (hb_ms >= 5000) {
            /* Метрика плавности: худший и средний вызов lv_timer_handler и
             * сколько полос реально отправлено на панель за окно. */
            ESP_LOGI(TAG, "alive: heap=%u psram=%u ui: max=%u ms avg=%u ms bands=%u flush=%u us",
                     (unsigned)esp_get_free_heap_size(),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                     (unsigned)(hb_max_us / 1000),
                     (unsigned)(hb_loops ? (hb_sum_us / hb_loops) / 1000 : 0),
                     (unsigned)(s_flush_bands - hb_bands0),
                     (unsigned)(s_flush_bands > hb_bands0
                                    ? s_flush_us / (s_flush_bands - hb_bands0)
                                    : 0));
            hb_ms = 0;
            hb_max_us = 0;
            hb_sum_us = 0;
            hb_loops = 0;
            hb_bands0 = s_flush_bands;
            s_flush_us = 0;
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Automatika HMI starting");

    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t loop_err = esp_event_loop_create_default();
    if (loop_err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(loop_err);

    esp_err_t wifi_err = hmi_wifi_init();
    if (wifi_err != ESP_OK) {
        ESP_LOGW(TAG, "HMI Wi-Fi init failed: %s", esp_err_to_name(wifi_err));
    }

    hmi_predictor_init();

    s_lvgl_mux = xSemaphoreCreateRecursiveMutex();
    assert(s_lvgl_mux);
    s_ui_ready = xSemaphoreCreateBinary();
    assert(s_ui_ready);

    /* The LVGL task is created before the RGB panel / touch / LVGL object
     * allocations, and its stack lives in PSRAM: internal RAM is what the RGB
     * panel needs for its DMA bounce buffer. This mirrors the official
     * Waveshare example (esp_lvgl_adapter: stack_in_psram = true, 12 KB).
     * Keeping the stack in internal RAM is what produced both
     * "LVGL task create failed" and "no mem for bounce buffer". */
    log_internal_heap("boot: before lvgl task");
    bool lvgl_task_ok = false;
    bool lvgl_stack_psram = false;
    if (xTaskCreatePinnedToCoreWithCaps(lvgl_task, "lvgl", 12 * 1024, NULL, 6, NULL, 1,
                                       MALLOC_CAP_SPIRAM) == pdPASS) {
        ESP_LOGI(TAG, "lvgl task: %u B stack in PSRAM", 12u * 1024u);
        lvgl_task_ok = true;
        lvgl_stack_psram = true;
    } else {
        ESP_LOGW(TAG, "lvgl task: PSRAM stack failed, falling back to internal RAM");
        log_internal_heap("boot: lvgl psram stack failed");
        const size_t stacks[] = {16 * 1024, 12 * 1024, 8 * 1024};
        for (size_t i = 0; i < sizeof(stacks) / sizeof(stacks[0]); ++i) {
            if (xTaskCreatePinnedToCore(lvgl_task, "lvgl", stacks[i], NULL, 6, NULL, 1) == pdPASS) {
                ESP_LOGI(TAG, "lvgl task: %u B stack in internal RAM", (unsigned)stacks[i]);
                lvgl_task_ok = true;
                break;
            }
            ESP_LOGW(TAG, "lvgl task create failed (%u B stack)", (unsigned)stacks[i]);
            log_internal_heap("boot: lvgl task retry");
        }
    }
    if (!lvgl_task_ok) ESP_LOGE(TAG, "UI unavailable: no LVGL task");

    /* The RGB panel allocates its DMA bounce buffer in internal RAM: ask for
     * the official 10 lines (16 KB) only when the LVGL stack did not take that
     * block. */
    uint8_t bounce_lines = lvgl_stack_psram ? 10 : 6;
    log_internal_heap("boot: before rgb lcd init");
    /* Один кадровый буфер: рисуем частично в полосу, второй FB (768 КБ PSRAM)
     * не используется. */
    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init(1, bounce_lines, &s_panel, &s_touch));
    ESP_ERROR_CHECK(waveshare_rgb_lcd_backlight_on());

    esp_err_t sd_err = hmi_storage_init();
    if (sd_err != ESP_OK) {
        ESP_LOGW(TAG, "HMI SD not available: %s (continuing without SD)", esp_err_to_name(sd_err));
    } else {
        esp_err_t ds_err = hmi_data_store_init();
        if (ds_err != ESP_OK) {
            ESP_LOGW(TAG, "HMI data store init failed: %s", esp_err_to_name(ds_err));
        }
    }

    esp_err_t svc_err = hmi_data_service_init();
    if (svc_err != ESP_OK) {
        ESP_LOGW(TAG, "HMI data service init failed: %s", esp_err_to_name(svc_err));
    }

    lv_init();

    size_t buf_pixels = EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES;
    void *fb0 = NULL;
    void *fb1 = NULL;
    esp_err_t fb_err = esp_lcd_rgb_panel_get_frame_buffer(s_panel, 1, &fb0);
    if (fb_err != ESP_OK) {
        ESP_LOGE(TAG, "RGB frame buffer unavailable: %s", esp_err_to_name(fb_err));
    }
    ESP_ERROR_CHECK(fb_err);
    ESP_LOGI(TAG, "ui: RGB frame buffer %p", fb0);

    /* Полный кадр 800x480 в direct-режиме перерисовывает 768 КБ PSRAM на
     * каждое изменение (дашборд обновляется дважды в секунду) — это и видно
     * как «дёргание». Рисуем в небольшую полосу в internal RAM и копируем
     * только изменившиеся области; на крайний случай остаётся direct-режим. */
    enum { LVGL_BAND_LINES = 16 };
    size_t band_pixels = (size_t)EXAMPLE_LCD_H_RES * LVGL_BAND_LINES;
    /* Полоса в internal RAM: LVGL блендит текст/графики без промахов кэша в
     * PSRAM (после -Os и ужатых Wi-Fi буферов там ~76 КБ). Если RAM нет —
     * падаем в PSRAM, затем в direct-режим. */
    void *band = heap_caps_malloc(band_pixels * sizeof(lv_color_t),
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    bool partial = band != NULL;
    if (!partial)
        band = heap_caps_malloc(band_pixels * sizeof(lv_color_t),
                                MALLOC_CAP_SPIRAM);
    if (band) partial = true;

    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t disp_drv;

    if (partial) {
        lv_disp_draw_buf_init(&draw_buf, (lv_color_t *)band, NULL, band_pixels);
        ESP_LOGI(TAG, "ui: partial render, %d-line band", LVGL_BAND_LINES);
    } else {
        lv_disp_draw_buf_init(&draw_buf, (lv_color_t *)fb0, (lv_color_t *)fb1,
                              buf_pixels);
        ESP_LOGW(TAG, "ui: no band buffer, direct render into panel FBs");
    }

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = EXAMPLE_LCD_H_RES;
    disp_drv.ver_res = EXAMPLE_LCD_V_RES;
    disp_drv.flush_cb = lvgl_flush_cb;
    disp_drv.draw_buf = &draw_buf;
    disp_drv.user_data = s_panel;
    disp_drv.full_refresh = partial ? 0 : 1;
    disp_drv.direct_mode = partial ? 0 : 1;
    lv_disp_t *disp = lv_disp_drv_register(&disp_drv);
    assert(disp != NULL);
    (void)disp;

    if (s_touch) {
        static lv_indev_drv_t indev_drv;
        lv_indev_drv_init(&indev_drv);
        indev_drv.type = LV_INDEV_TYPE_POINTER;
        indev_drv.read_cb = lvgl_touch_cb;
        indev_drv.user_data = s_touch;
        /* Свайпы должны срабатывать и на медленном движении: по умолчанию
         * LVGL требует 3 px за кадр (медленный свайп сбрасывается и
         * превращается в клик) и 50 px пути. */
        indev_drv.gesture_limit = 30;
        indev_drv.gesture_min_velocity = 1;
        lv_indev_t *indev = lv_indev_drv_register(&indev_drv);
        assert(indev != NULL);
        (void)indev;
    }

    const esp_timer_create_args_t tick_args = {
        .callback = &lvgl_tick_cb,
        .name = "lv_tick",
    };
    esp_timer_handle_t tick_timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer, 2000));

    ESP_LOGI(TAG, "boot: CAN init");
    hmi_can_init();

    ESP_LOGI(TAG, "boot: link cfg");
    hmi_link_cfg_init();
    const hmi_link_cfg_t *link = hmi_link_cfg_get();
    ESP_LOGI(TAG, "boot: wifi reserve -> %s:%u", link->host, (unsigned)link->port);
    esp_err_t res_err = hmi_wifi_reserve_init(link->host, link->port);
    if (res_err == ESP_ERR_INVALID_STATE) {
        ESP_LOGI(TAG, "wifi reserve: no controller address configured");
    } else if (res_err != ESP_OK) {
        ESP_LOGW(TAG, "wifi reserve init failed: %s", esp_err_to_name(res_err));
    }

    ESP_LOGI(TAG, "HMI ready: 800x480, CAN %d kbps TX=%d RX=%d, poll %d ms",
             HMI_CAN_BITRATE_KBPS, HMI_CAN_TX_GPIO, HMI_CAN_RX_GPIO, HMI_POLL_MS);
    log_internal_heap("boot: done");

    if (lvgl_task_ok) {
        xSemaphoreGive(s_ui_ready);
    } else {
        ESP_LOGE(TAG, "UI not built: LVGL task was never created");
    }
}
