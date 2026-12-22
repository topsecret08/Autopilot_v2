/*
 * Содержимое экранов, сгенерированных из ui_tree/menu_tree.json.
 *
 * ui_generated.c хранит только таблицы id/заголовков и диспетчер. Здесь
 * рисуются все 216 экранов дерева:
 *   - меню-узлы показывают сетку своих детей из menu_tree.json;
 *   - листья рендерятся семействами (dash/charts/journal/alarms/report/
 *     params/equipment/limits/recipes/prep/diag/sys) из телеметрии, CAN,
 *     SD-карты и системных вызовов ESP-IDF.
 *
 * Ни один экран не показывает заглушку: если источник недоступен, выводится
 * фактическое состояние (нет связи CAN, SD не найдена, нет файлов и т.п.)
 * и действие для повторной проверки.
 */

#include "ui_gen_content.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"

#include "ai/page_predictor.h"
#include "hmi_can.h"
#include "hmi_data_service.h"
#include "hmi_link_cfg.h"
#include "hmi_storage.h"
#include "hmi_telemetry.h"
#include "hmi_wifi.h"
#include "hmi_wifi_reserve.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"
#include "ui_custom_layout.h"
#include "ui_layout.h"
#include "ui_metrics.h"
#include "ui_nav.h"
#include "ui_gestures.h"
#include "ui_docs.h"
#include <stdatomic.h>
#include "waveshare_rgb_lcd_port.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#if defined(__has_include)
#if __has_include("driver/temperature_sensor.h")
#include "driver/temperature_sensor.h"
#define UI_GEN_HAVE_TSENS 1
#endif
#endif

#define UI_GEN_MAX_FILES 16
#define UI_GEN_PATH_LEN  96

#define EQ_CFG_MAGIC 0x45513031u  /* "EQ01" */
typedef struct {
    uint32_t magic;
    uint32_t mask;
    uint32_t crc;
} eq_cfg_t;

#define C_WHITE  lv_color_hex(UI_WHITE)
#define C_MUTED  lv_color_hex(UI_MUTED_BLUE)
#define C_CYAN   lv_color_hex(UI_NEON_CYAN)
#define C_GREEN  lv_color_hex(UI_BRIGHT_GREEN)
#define C_YELLOW lv_color_hex(UI_WARN_YELLOW)
#define C_ORANGE lv_color_hex(UI_WARN_ORANGE)
#define C_RED    lv_color_hex(UI_HMI_DANGER_BRIGHT)
#define C_CHART_TEMP  lv_color_hex(UI_HMI_CHART_TEMP)
#define C_CHART_STEAM lv_color_hex(UI_HMI_CHART_STEAM)

typedef struct screen_ctx screen_ctx_t;

struct screen_ctx {
    ui_gen_screen_t id;
    lv_obj_t *scr;
    lv_timer_t *timer;
    lv_obj_t *status;
    int mode;
    int aux;             /* ротация CAN-полей в таймере */
    int confirm_ms;      /* двухшаговое подтверждение */
    lv_obj_t *lbl[24];   /* обновляемые значения */
    float pf_val[11];
    lv_obj_t *start_btn, *auto_btn;
    bool controls_locked;
    lv_chart_series_t *ser[3];
    lv_obj_t *chart;
    lv_obj_t *slider;
    uint32_t eq_mask;
    lv_obj_t *eq_test_btn;
    lv_obj_t *eq_test_lbl;
    lv_obj_t *eq_cb[22];
    lv_obj_t *eq_tbtn[22];
    lv_obj_t *sw_auto;
    lv_obj_t *content;
    uint8_t tab;
    int nfiles;
    char files[UI_GEN_MAX_FILES][UI_GEN_PATH_LEN];
    char sel[UI_GEN_PATH_LEN];
    lv_obj_t *list;
    char dir[UI_GEN_PATH_LEN];
    char ext[8];
    lv_event_cb_t file_cb;
    char conf[32];
};

static screen_ctx_t *s_ctx;

/* Активный тест исполнителя (оборудование): один на экран. */
static lv_timer_t *s_eq_test_timer;
static screen_ctx_t *s_test_owner;
static void eq_test_finish(bool show_result);
static lv_obj_t *s_eq_test_lbl;
static int s_eq_test_ch = -1;

/* NVS-запись нельзя делать из LVGL-задачи: её стек лежит в PSRAM, а
 * spi_flash на время записи отключает кэш → assert
 * esp_task_stack_is_sane_cache_disabled(). Все сохранения уходят в очередь,
 * пишет отдельная задача с внутренним стеком. */
enum { UI_ST_SCREEN = 1, UI_ST_MODE, UI_ST_EQ, UI_ST_RECIPE, UI_ST_LAYOUT, UI_ST_DISPLAY, UI_ST_LINK };

typedef struct {
    uint8_t version, brightness, text_size, gestures;
} display_settings_t;
static display_settings_t s_display = {1, 100, 1, 7};
static lv_obj_t *s_dimmer;
static atomic_int s_display_result;
static void display_init(void);

typedef struct {
    uint8_t kind;
    int8_t mode;                 /* -1 — режим не менять/неизвестен */
    uint16_t screen;
    uint32_t mask;
    char recipe[UI_GEN_PATH_LEN];
    display_settings_t display;
    char host[64];
    char wifi_ssid[33];
    char wifi_pass[65];
    uint16_t port;
    bool set_wifi;
} ui_state_job_t;
static atomic_int s_link_result;

static QueueHandle_t s_state_q;

static void ui_state_worker(void *arg)
{
    (void)arg;
    ui_state_job_t j;
    for (;;) {
        if (xQueueReceive(s_state_q, &j, portMAX_DELAY) != pdTRUE) continue;
        nvs_handle_t h;
        if (j.kind == UI_ST_LINK) {
            hmi_link_cfg_t cfg = *hmi_link_cfg_get();
            snprintf(cfg.host, sizeof(cfg.host), "%s", j.host);
            if (j.port) cfg.port = j.port;
            if (j.set_wifi) {
                snprintf(cfg.ssid, sizeof(cfg.ssid), "%s", j.wifi_ssid);
                snprintf(cfg.pass, sizeof(cfg.pass), "%s", j.wifi_pass);
            }
            esp_err_t err = hmi_link_cfg_save(&cfg);
            if (err == ESP_OK) {
                hmi_wifi_reserve_stop();
                if (cfg.host[0]) err = hmi_wifi_reserve_init(cfg.host, cfg.port);
            }
            s_link_result = err == ESP_OK ? 1 : -1;
        } else if (j.kind == UI_ST_DISPLAY) {
            esp_err_t err = nvs_open("ui", NVS_READWRITE, &h);
            if (err == ESP_OK) {
                err = nvs_set_blob(h, "display", &j.display, sizeof(j.display));
                if (err == ESP_OK) err = nvs_commit(h);
                nvs_close(h);
            }
            s_display_result = err == ESP_OK ? 1 : -1;
        } else if (j.kind == UI_ST_SCREEN) {
            if (nvs_open("ui", NVS_READWRITE, &h) == ESP_OK) {
                nvs_set_u8(h, "ver", 2);
                nvs_set_u16(h, "screen", j.screen);
                if (j.mode >= 0) nvs_set_u8(h, "mode", (uint8_t)j.mode);
                nvs_commit(h);
                nvs_close(h);
            }
        } else if (j.kind == UI_ST_MODE) {
            if (j.mode >= 0 && nvs_open("ui", NVS_READWRITE, &h) == ESP_OK) {
                nvs_set_u8(h, "mode", (uint8_t)j.mode);
                nvs_commit(h);
                nvs_close(h);
            }
        } else if (j.kind == UI_ST_EQ) {
            eq_cfg_t cfg = { .magic = EQ_CFG_MAGIC, .mask = j.mask };
            cfg.crc = esp_rom_crc32_le(0, (const uint8_t *)&cfg,
                                       offsetof(eq_cfg_t, crc));
            char key[8];
            snprintf(key, sizeof(key), "eq_%d", j.mode);
            if (nvs_open("hmicfg", NVS_READWRITE, &h) == ESP_OK) {
                nvs_set_blob(h, key, &cfg, sizeof(cfg));
                nvs_commit(h);
                nvs_close(h);
            }
        } else if (j.kind == UI_ST_RECIPE) {
            if (j.mode >= 0 && nvs_open("ui", NVS_READWRITE, &h) == ESP_OK) {
                char key[16];
                snprintf(key, sizeof(key), "recipe_%d", j.mode);
                nvs_set_str(h, key, j.recipe);
                nvs_commit(h);
                nvs_close(h);
            }
        } else if (j.kind == UI_ST_LAYOUT) {
            if (j.mode >= 0 && nvs_open("ui", NVS_READWRITE, &h) == ESP_OK) {
                char key[16];
                snprintf(key, sizeof(key), "screen_%d", j.mode);
                if (j.recipe[0]) nvs_set_str(h, key, j.recipe);
                else nvs_erase_key(h, key);
                nvs_commit(h);
                nvs_close(h);
            }
        }
    }
}

static bool ui_state_queue_init(void)
{
    if (s_state_q) return true;
    s_state_q = xQueueCreate(16, sizeof(ui_state_job_t));
    if (!s_state_q) return false;
    if (xTaskCreate(ui_state_worker, "ui_state", 4096, NULL, 2, NULL) != pdPASS) {
        vQueueDelete(s_state_q);
        s_state_q = NULL;
        return false;
    }
    return true;
}

static void ui_state_post(const ui_state_job_t *j)
{
    if (!ui_state_queue_init()) return;
    (void)xQueueSend(s_state_q, j, 0);
}

/* ======================= общие помощники ======================= */

static int mode_from_suffix(const char *id)
{
    static const struct { const char *suffix; int mode; } map[] = {
        { "distillation", 0 }, { "rectification", 1 }, { "beer", 2 },
        { "pvk", 3 }, { "nbk", 4 }, { "vacuum", 5 }, { "double", 6 },
        { "fermentation", 8 },
    };
    if (!id) return 0;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strstr(id, map[i].suffix)) return map[i].mode;
    }
    return 0;
}

static const char *mode_name(int mode)
{
    static const char *names[9] = {
        "Дистилляция", "Ректификация", "Пивоварня", "ПВК", "НБК",
        "Вакуум", "Двойная", "Габриэль", "Брожение"
    };
    return (mode >= 0 && mode < 9) ? names[mode] : "Режим";
}

static const char *mode_can_key(int mode)
{
    static const char *keys[9] = {
        "distill", "rectify", "beer", "pvk", "nbk",
        "vacuum", "double", "gabriel", "ferment"
    };
    return (mode >= 0 && mode < 9) ? keys[mode] : "distill";
}

/* Суффикс id экранов режима (dash_/settings_/equipment_/alarms_/...). */
static const char *mode_suffix(int mode)
{
    static const char *sfx[9] = {
        "distillation", "rectification", "beer", "pvk", "nbk",
        "vacuum", "double", "double", "fermentation"
    };
    return (mode >= 0 && mode < 9) ? sfx[mode] : "distillation";
}

/* NVS пишет фоновая задача; переходы между экранами видят выбор сразу. */
static int s_selected_mode = -1;
static int ui_mode_load(void)
{
    if (s_selected_mode >= 0) return s_selected_mode;
    uint8_t mode = 0;
    nvs_handle_t h;
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "mode", &mode);
        nvs_close(h);
    }
    if (mode == 7) mode = 6;             /* Габриэль — алиас двойной */
    if (mode > 8) mode = 0;
    return mode;
}

static void ui_mode_store(int mode)
{
    if (mode < 0 || mode > 8) return;
    if (mode == 7) mode = 6;
    s_selected_mode = mode;
    ui_state_job_t j = { .kind = UI_ST_MODE, .mode = (int8_t)mode };
    ui_state_post(&j);
}

/* Режим по суффиксу id экрана; -1 — экран вне режима (меню, система). */
static int mode_from_id(const char *name)
{
    static const struct { const char *sfx; int mode; } map[] = {
        { "distillation", 0 }, { "rectification", 1 }, { "beer", 2 },
        { "pvk", 3 }, { "nbk", 4 }, { "vacuum", 5 }, { "double", 6 },
        { "gabriel", 6 }, { "fermentation", 8 },
    };
    if (!name) return -1;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (strstr(name, map[i].sfx)) return map[i].mode;
    return -1;
}

/* Режим экрана: из суффикса id, иначе — последний выбранный (B1). */
static int screen_mode(ui_gen_screen_t id)
{
    int m = mode_from_id(ui_gen_id_name(id));
    return m >= 0 ? m : ui_mode_load();
}

void ui_state_note_screen(ui_gen_screen_t id)
{
    if ((int)id < 0 || id >= UI_GEN_COUNT) return;
    ui_state_job_t j = {
        .kind = UI_ST_SCREEN,
        .mode = (int8_t)mode_from_id(ui_gen_id_name(id)),
        .screen = (uint16_t)id,
    };
    if (j.mode >= 0) s_selected_mode = j.mode;
    ui_state_post(&j);
}

/* Выбор пользовательского экрана для режима (NVS ui/screen_<mode>).
 * Пустая строка — вернуть штатный дашборд. */
void ui_state_layout_store(int mode, const char *name)
{
    if (mode < 0 || mode > 8) return;
    ui_state_job_t j = { .kind = UI_ST_LAYOUT, .mode = (int8_t)mode };
    snprintf(j.recipe, sizeof(j.recipe), "%s", name ? name : "");
    ui_state_post(&j);
}

/* Действие «Выбрать режим» с пользовательского экрана. */
void ui_state_mode_select(int mode)
{
    if (mode < 0 || mode > 8) return;
    ui_mode_store(mode);
    char sid[40];
    snprintf(sid, sizeof(sid), "work_%s", mode_suffix(mode));
    int id = ui_gen_find(sid);
    if (id < 0) {
        snprintf(sid, sizeof(sid), "dash_%s", mode_suffix(mode));
        id = ui_gen_find(sid);
    }
    if (id >= 0) ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)id });
}

ui_gen_screen_t ui_state_start_screen(void)
{
    display_init();
    uint16_t id = UI_GEN_MAIN;
    nvs_handle_t h;
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        uint8_t ver = 0;
        if (nvs_get_u8(h, "ver", &ver) == ESP_OK && ver == 2)
            nvs_get_u16(h, "screen", &id);
        nvs_close(h);
    }
    if (id < UI_GEN_COUNT && id != UI_GEN_MAIN &&
        mode_from_id(ui_gen_id_name((ui_gen_screen_t)id)) >= 0)
        return (ui_gen_screen_t)id;

    char sid[48];
    int mode = ui_mode_load();
    snprintf(sid, sizeof(sid), "work_%s", mode_suffix(mode));
    int work = ui_gen_find(sid);
    if (work >= 0) return (ui_gen_screen_t)work;
    snprintf(sid, sizeof(sid), "dash_%s", mode_suffix(mode));
    int dash = ui_gen_find(sid);
    return dash >= 0 ? (ui_gen_screen_t)dash : UI_GEN_MAIN;
}

ui_gen_screen_t ui_state_alarms_screen(void)
{
    int id = ui_gen_find("alarms");
    return id >= 0 ? (ui_gen_screen_t)id : UI_GEN_MAIN;
}

static void settings_show(screen_ctx_t *c, int tab);

bool ui_state_settings_swipe(int delta)
{
    if (!s_ctx || s_ctx->id != UI_GEN_SETTINGS || !s_ctx->content)
        return false;
    int tab = ((int)s_ctx->tab + delta + 5) % 5;
    settings_show(s_ctx, tab);
    return true;
}

static bool s_theme_loaded;
static uint32_t s_theme_color = UI_HMI_BG_DEEP;

static uint32_t theme_bg(void)
{
    if (!s_theme_loaded) {
        s_theme_loaded = true;
        char buf[24] = {0};
        if (hmi_storage_read_file(HMI_SD_MOUNT_POINT "/logs/ui_theme.txt",
                                  buf, sizeof(buf)) > 0) {
            unsigned long v = strtoul(buf, NULL, 16);
            if (v > 0xFFFFFF) v = 0xFFFFFF;
            if (v > 0) s_theme_color = (uint32_t)v;
        }
    }
    return s_theme_color;
}

static void theme_apply(lv_obj_t *scr)
{
    if (!scr) return;
    /* Фон экрана из макета: тёмный градиент сверху вниз. */
    lv_obj_set_style_bg_color(scr, lv_color_hex(theme_bg()), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(UI_HMI_BG_TOP), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
}

static void set_status(const char *fmt, ...)
{
    if (!s_ctx || !s_ctx->status) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    lv_label_set_text(s_ctx->status, buf);
}

static void set_lbl(lv_obj_t *lbl, const char *text, lv_color_t color)
{
    if (!lbl) return;
    lv_label_set_text(lbl, text ? text : "—");
    lv_obj_set_style_text_color(lbl, color, 0);
}

/* Периодические экраны обновляются раз в секунду, а lv_label_set_text_fmt()
 * инвалидирует метку даже при том же тексте. Не трогаем метку, если строка
 * не изменилась — иначе весь дашборд перерисовывается впустую. Длинные
 * строки (>127) собираются в куче, чтобы ничего не обрезать. */
static void set_text_if_changed(lv_obj_t *lbl, const char *fmt, ...)
{
    if (!lbl || !fmt) return;

    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); return; }

    char stackbuf[128];
    char *buf = stackbuf;
    if ((size_t)need >= sizeof(stackbuf)) {
        buf = (char *)malloc((size_t)need + 1);
        if (!buf) { va_end(ap2); return; }
    }
    vsnprintf(buf, (size_t)need + 1, fmt, ap2);
    va_end(ap2);

    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, buf) == 0) {
        if (buf != stackbuf) free(buf);
        return;
    }
    lv_label_set_text(lbl, buf);
    if (buf != stackbuf) free(buf);
}

static void set_str_if_changed(lv_obj_t *lbl, const char *text)
{
    if (!lbl || !text) return;
    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, text) == 0) return;
    lv_label_set_text(lbl, text);
}

/* Имена стадий proc_stage_t — те же строки, что в контроллере
 * (state_stage_name), чтобы HMI и контроллер говорили одинаково. */
static const char *stage_name(uint8_t stg)
{
    static const char *n[] = {
        "Ожидание", "Нагрев", "Стабилизация", "Головы", "Тело",
        "Хвосты", "Охлаждение", "Готово", "Проверка", "Разгон",
        "Работа", "Ошибка"
    };
    return stg < 12 ? n[stg] : "?";
}

static void fmt_uptime(uint32_t sec, char *out, size_t len)
{
    unsigned d = sec / 86400u;
    unsigned h = (sec % 86400u) / 3600u;
    unsigned m = (sec % 3600u) / 60u;
    unsigned s = sec % 60u;
    if (d) snprintf(out, len, "%ud %02u:%02u:%02u", d, h, m, s);
    else snprintf(out, len, "%02u:%02u:%02u", h, m, s);
}

static void ctx_delete_cb(lv_event_t *e)
{
    screen_ctx_t *c = (screen_ctx_t *)lv_event_get_user_data(e);
    if (!c) return;
    if (c->timer) {
        lv_timer_del(c->timer);
        c->timer = NULL;
    }
    if (s_test_owner == c) eq_test_finish(false);
    if (s_ctx == c) s_ctx = NULL;
    free(c);
}

static lv_obj_t *make_body(lv_obj_t *scr)
{
    lv_obj_t *b = lv_obj_create(scr);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_pad_gap(b, UI_L_GAP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    return b;
}

static void on_back_cb(lv_event_t *e);
static void on_overflow_reset(lv_event_t *e);
static void on_safety_reset(lv_event_t *e);

static void nav_cb(lv_event_t *e);

static void add_footer(lv_obj_t *scr, ui_gen_screen_t id)
{
    static const struct { ui_gen_screen_t id; const char *text; } tabs[] = {
        { UI_GEN_MAIN, "Главная" }, { UI_GEN_MODES, "Режимы" },
        { UI_GEN_SETTINGS, "Настройка" }, { UI_GEN_JOURNAL, "Журнал" },
        { UI_GEN_REPORT, "Отчёт" }
    };
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_PCT(100), UI_L_FOOTER_H);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(bar, 6, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = -1; i < 5; ++i) {
        bool back = i < 0;
        bool selected = back ? id == UI_GEN_MAIN : tabs[i].id == id;
        lv_obj_t *b = lv_btn_create(bar);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, LV_PCT(100));
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_radius(b, 10, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(selected && !back ?
                                   0x17423F : UI_GLASS), 0);
        lv_obj_center(ui_fut_label(b, back ? "Назад" : tabs[i].text,
                      &cyr_16, selected ? (back ? C_MUTED : C_CYAN) : C_WHITE));
        if (selected) lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
        else if (back) lv_obj_add_event_cb(b, on_back_cb, LV_EVENT_CLICKED, NULL);
        else lv_obj_add_event_cb(b, nav_cb, LV_EVENT_CLICKED, (void *)(intptr_t)tabs[i].id);
    }
}

static const char *screen_title(ui_gen_screen_t id)
{
    if (id == UI_GEN_SYS_UI_INPUT) return "Сенсорные жесты";
    if (id == UI_GEN_SYS_UI_FONT) return "Размер текста меню";
    if (id == UI_GEN_SYS_UI_BRIGHTNESS) return "Яркость и сон";
    if (id == UI_GEN_CALC_STRENGTH) return "ABV по плотности";
    if (id == UI_GEN_CALC_TEMP) return "Крепость по температуре";
    if (id == UI_GEN_CALC_FLOW) return "Расчёт выхода";
    if (id == UI_GEN_CALC_UNITS) return "Разбавление спирта";
    return ui_gen_title(id);
}

static screen_ctx_t *ctx_create(ui_gen_screen_t id, const char *stage,
                                lv_obj_t **body_out)
{
    screen_ctx_t *c = (screen_ctx_t *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->id = id;
    c->mode = screen_mode(id);

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(scr, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(scr, UI_L_GAP, 0);
    theme_apply(scr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    const char *name = ui_gen_id_name(id);
    if (name && strncmp(name, "dash_", 5) == 0)
        ui_fut_header(scr, mode_name(c->mode), "Управление");
    else if (id == UI_GEN_MODES)
        ui_fut_header(scr, "Выбор режима", "Автопилот");
    else
        ui_fut_header(scr, screen_title(id), stage ? stage : mode_name(c->mode));

    c->scr = scr;
    *body_out = make_body(scr);
    add_footer(scr, id);
    lv_obj_add_event_cb(scr, ctx_delete_cb, LV_EVENT_DELETE, c);
    s_ctx = c;
    return c;
}

static lv_obj_t *card(lv_obj_t *parent, const char *caption, int grow)
{
    lv_obj_t *c = ui_fut_panel(parent);
    lv_obj_set_flex_grow(c, grow > 0 ? grow : 1);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(c, 8, 0);
    lv_obj_set_style_pad_gap(c, 2, 0);
    if (caption) ui_fut_label(c, caption, &cyr_14, C_MUTED);
    return c;
}

static lv_obj_t *row_item(lv_obj_t *parent, const char *name,
                          const char *value, lv_color_t color,
                          lv_obj_t **value_out)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, 27);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *n = ui_fut_label(r, name, &cyr_14, C_MUTED);
    lv_obj_set_flex_grow(n, 1);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_t *v = ui_fut_label(r, value ? value : "—", &cyr_16, color);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    if (value_out) *value_out = v;
    return v;
}

/* KPI-карточка из макета (.kcard): подпись, крупное значение, строка снизу. */
static lv_obj_t *kpi_tile(lv_obj_t *parent, const char *caption,
                          lv_obj_t **value_out, lv_obj_t **foot_out,
                          lv_color_t color)
{
    lv_obj_t *t = ui_fut_panel(parent);
    lv_obj_set_flex_grow(t, 1);
    lv_obj_set_height(t, LV_PCT(100));
    lv_obj_set_style_pad_all(t, 8, 0);
    lv_obj_set_style_pad_gap(t, 2, 0);
    lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(t, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cap = ui_fut_label(t, caption, &cyr_14, C_MUTED);
    lv_obj_set_width(cap, LV_PCT(100));
    lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);

    lv_obj_t *v = ui_fut_label(t, "—", &cyr_28, color);
    lv_obj_set_width(v, LV_PCT(100));
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    if (value_out) *value_out = v;

    if (!foot_out) return t;
    lv_obj_t *f = ui_fut_label(t, " ", &cyr_14, C_MUTED);
    lv_obj_set_width(f, LV_PCT(100));
    lv_label_set_long_mode(f, LV_LABEL_LONG_DOT);
    if (foot_out) *foot_out = f;
    return t;
}

/* Точка легенды с подписью, как .legend в макете. */
static void legend_item(lv_obj_t *row, const char *text, lv_color_t color)
{
    (void)ui_fut_dot(row, color, 9);
    ui_fut_label(row, text, &cyr_12, C_MUTED);
}

/* Кнопка командной строки: фиксированная ширина, чтобы ряд не «плясал». */
static lv_obj_t *cmd_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb,
                         uint32_t color, uint32_t text_color, int width)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, width, 44);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x273644), LV_STATE_DISABLED);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = ui_fut_label(b, text, &cyr_16, lv_color_hex(text_color));
    lv_obj_set_style_text_color(l, C_MUTED, LV_STATE_DISABLED);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *tile_row(lv_obj_t *parent, int height)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, height);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_pad_gap(r, UI_L_GAP, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

static lv_obj_t *action_row(lv_obj_t *parent, int height)
{
    return tile_row(parent, height);
}

static lv_obj_t *action_btn(lv_obj_t *parent, const char *text,
                            lv_event_cb_t cb, void *ud, uint32_t color)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t *l = ui_fut_label(b, text, &cyr_16, C_WHITE);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *scroll_panel(lv_obj_t *parent)
{
    lv_obj_t *p = ui_fut_panel(parent);
    lv_obj_set_width(p, LV_PCT(100));
    lv_obj_set_flex_grow(p, 1);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(p, 6, 0);
    lv_obj_set_style_pad_gap(p, 3, 0);
    lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(p, LV_DIR_VER);
    return p;
}

static int scan_files(const char *dir, const char *ext,
                      char names[][UI_GEN_PATH_LEN], int max)
{
    char raw[24][64];
    int n = hmi_storage_list_dir(dir, raw, 24);
    if (n < 0) n = 0;
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        size_t len = strlen(raw[i]);
        if (ext && ext[0]) {
            size_t el = strlen(ext);
            if (len < el) continue;
            if (strcmp(raw[i] + len - el, ext) != 0) continue;
        }
        snprintf(names[k], UI_GEN_PATH_LEN, "%.*s", UI_GEN_PATH_LEN - 1, raw[i]);
        k++;
    }
    return k;
}

static void list_row(lv_obj_t *list, const char *text, const char *sub,
                     lv_event_cb_t cb, void *ud)
{
    lv_obj_t *r = ui_fut_panel(list);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, sub ? 46 : 40);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(r, 6, 0);
    lv_obj_set_style_pad_gap(r, 8, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    if (cb) lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, ud);

    lv_obj_t *l = ui_fut_label(r, text, &cyr_16, C_WHITE);
    lv_obj_set_flex_grow(l, 1);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    if (sub) {
        lv_obj_t *s = ui_fut_label(l, sub, &cyr_12, C_MUTED);
        (void)s;
    }
    ui_fut_label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_18, C_CYAN);
}

static void nav_cb(lv_event_t *e)
{
    ui_gen_screen_t target =
        (ui_gen_screen_t)(intptr_t)lv_event_get_user_data(e);
    const char *name = ui_gen_id_name(target);
    /* Если для режима выбран пользовательский экран — «Дашборд» открывает его. */
    if (name && strncmp(name, "dash_", 5) == 0) {
        int m = mode_from_suffix(name);
        char lay[40];
        if (ui_custom_layout_name(m, lay, sizeof(lay))) {
            ui_mode_store(m);
            ui_nav_show((ui_target_t){ UI_TARGET_CUSTOM, (uint16_t)m });
            return;
        }
    }
    ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)target });
}

static void go_back(void)
{
    if (!ui_nav_back()) {
        ui_nav_show((ui_target_t){ UI_TARGET_GEN, UI_GEN_MAIN });
    }
}

static void on_back_cb(lv_event_t *e)
{
    (void)e;
    go_back();
}

/* ======================= меню-узлы ======================= */

/* Карточки главного меню — тексты и иконки из HTML-макета (hmi_preview.html). */
static const struct {
    const char *sid;
    const char *icon;
    const char *title;
    const char *sub;
} MAIN_CARDS[4] = {
    { "recipe_load", LV_SYMBOL_DIRECTORY, "Рецепты",
      "Загрузить с карты памяти" },
    { "preparation", LV_SYMBOL_LIST,     "Подготовка",
      "Профили · Калибровка" },
    { "diagnostics", LV_SYMBOL_WARNING,  "Диагностика",
      "Журнал · Приводы · Сеть" },
    { "calculators", LV_SYMBOL_EDIT, "Калькуляторы",
      "Разбавление · Выход · Крепость" },
};

/* Строка сетки: дети растягиваются по высоте строки. */
static lv_obj_t *grid_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 12, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

/* Короткая подпись режима под названием (как .tsub в макете). */
static const struct {
    const char *description;
    const char *icon;
} mode_info[] = {
    [0] = { "Простой перегон", LV_SYMBOL_PLAY },
    [1] = { "Разделение на фракции", LV_SYMBOL_LIST },
    [2] = { "Затирание и варка", LV_SYMBOL_LOOP },
    [3] = { "Пароводяной котёл", LV_SYMBOL_SETTINGS },
    [4] = { "Непрерывная подача", LV_SYMBOL_SHUFFLE },
    [5] = { "Пониженное давление", LV_SYMBOL_DOWN },
    [6] = { "Два этапа перегонки", LV_SYMBOL_REFRESH },
    [8] = { "Поддержание температуры", LV_SYMBOL_TINT }
};

static void menu_card(lv_obj_t *row, int target, const char *icon,
                      const char *title, const char *sub, bool active)
{
    if (target < 0 || target >= UI_GEN_COUNT) return;
    lv_obj_t *b = ui_fut_menu_button(row, icon, title, sub, active, nav_cb,
                                     (void *)(intptr_t)target);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, LV_PCT(100));
}

/* PROCESS_IDLE занимает ноль, а номера экранов начинаются с нуля. */
static int running_mode(const hmi_telemetry_t *tm)
{
    if (!tm || !tm->link || (!tm->run && !tm->pause) ||
        !tm->mode_type || tm->mode_type > 9) return -1;
    return tm->mode_type - 1;
}

static int mode_target(const char *prefix, int mode)
{
    char sid[40];
    snprintf(sid, sizeof(sid), "%s_%s", prefix, mode_suffix(mode));
    return ui_gen_find(sid);
}

static lv_obj_t *create_modes_board(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, NULL, &body);
    if (!c) return NULL;
    /* Метка выбора не означает, что этот режим запущен. */
    static const int order[4][2] = { {0, 2}, {1, 8}, {6, 3}, {4, 5} };
    for (int r = 0; r < 4; ++r) {
        lv_obj_t *row = grid_row(body);
        for (int col = 0; col < 2; ++col) {
            int m = order[r][col];
            menu_card(row, mode_target("mode", m), mode_info[m].icon,
                      mode_name(m), mode_info[m].description, m == c->mode);
        }
    }
    return c->scr;
}

static lv_obj_t *create_mode_menu(ui_gen_screen_t id)
{
    int m = screen_mode(id);
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(scr, UI_L_GAP, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    theme_apply(scr);
    ui_fut_header(scr, mode_name(m), mode_info[m].description);
    lv_obj_t *body = make_body(scr);
    lv_obj_t *row = grid_row(body);
    menu_card(row, mode_target("dash", m), LV_SYMBOL_EYE_OPEN,
              "Рабочий экран", "Показания и управление", true);
    menu_card(row, mode_target("charts", m), LV_SYMBOL_BARS,
              "Графики", "Температуры и мощность", false);
    row = grid_row(body);
    menu_card(row, UI_GEN_RECIPE_LOAD, LV_SYMBOL_DIRECTORY,
              "Рецепты", "Загрузить с карты памяти", false);
    menu_card(row, UI_GEN_PREP_CHECK, LV_SYMBOL_OK,
              "Проверка", "Перед началом работы", false);
    add_footer(scr, id);
    return scr;
}

static const char *section_icon(ui_gen_screen_t id)
{
    switch (id) {
    case UI_GEN_EQUIPMENT: case UI_GEN_DIAG_ACTUATORS: return LV_SYMBOL_SETTINGS;
    case UI_GEN_DIAG_TEST: case UI_GEN_PREP_CHECK: return LV_SYMBOL_OK;
    case UI_GEN_PREP_PROFILES: case UI_GEN_SYS_ROLES: return LV_SYMBOL_LIST;
    case UI_GEN_PREP_IMPORT: case UI_GEN_SYS_UPDATE: return LV_SYMBOL_DOWNLOAD;
    case UI_GEN_PREP_EXPORT: case UI_GEN_DIAG_EXPORT: return LV_SYMBOL_UPLOAD;
    case UI_GEN_DIAG_JOURNAL: case UI_GEN_SYS_IO: return LV_SYMBOL_DIRECTORY;
    case UI_GEN_NETWORK: case UI_GEN_DIAG_NET_WIFI: return LV_SYMBOL_WIFI;
    case UI_GEN_SYS_INTERFACE: return LV_SYMBOL_IMAGE;
    case UI_GEN_SYS_SERVICE: case UI_GEN_PREP_CALIBRATION: return LV_SYMBOL_EDIT;
    case UI_GEN_DIAG_AI: return LV_SYMBOL_SHUFFLE;
    case UI_GEN_SYS_LANGUAGE: return LV_SYMBOL_KEYBOARD;
    default: return LV_SYMBOL_RIGHT;
    }
}

static lv_obj_t *create_menu(ui_gen_screen_t id)
{

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(scr, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(scr, UI_L_GAP, 0);
    theme_apply(scr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Pill этапа: на главном — активный режим, иначе — родительский раздел. */
    if (id == UI_GEN_MAIN)
        ui_fut_header(scr, "Главная", "Автопилот");
    else
        ui_fut_header(scr, screen_title(id), screen_title(ui_gen_parent(id)));

    lv_obj_t *grid = make_body(scr);
    lv_obj_set_style_pad_gap(grid, 12, 0);

    if (id == UI_GEN_MAIN) {
        const hmi_telemetry_t *tm = hmi_telemetry_get();
        const int running = running_mode(tm);
        if (running >= 0 && running != 7) {
            menu_card(grid_row(grid), mode_target("dash", running), LV_SYMBOL_EYE_OPEN,
                      mode_name(running), "Активный процесс · Открыть управление", true);
        } else {
            int target = ui_gen_find("modes");
            menu_card(grid_row(grid), target >= 0 ? target : UI_GEN_MODES,
                      LV_SYMBOL_PLAY, "Выбрать режим",
                      "Процесс не запущен · Начать работу", true);
        }
        for (int r = 0; r < 2; r++) {
            lv_obj_t *row = grid_row(grid);
            for (int cidx = 0; cidx < 2; cidx++) {
                int i = r * 2 + cidx;
                int target = ui_gen_find(MAIN_CARDS[i].sid);
                if (target < 0) continue;
                lv_obj_t *t = ui_fut_menu_button(row, MAIN_CARDS[i].icon,
                                                 MAIN_CARDS[i].title,
                                                 MAIN_CARDS[i].sub, false,
                                                 nav_cb,
                                                 (void *)(intptr_t)target);
                lv_obj_set_flex_grow(t, 1);
                lv_obj_set_height(t, LV_PCT(100));
            }
        }
    } else {
        int n = ui_gen_child_count(id);
        if (n <= 0) {
            lv_obj_t *l = ui_fut_label(grid, "В этом разделе нет экранов",
                                       &cyr_18, C_MUTED);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(l, LV_PCT(100));
            lv_obj_set_flex_grow(l, 1);
        } else {
        int cols = n <= 8 ? 2 : (n <= 12 ? 3 : 4);
            int rows = (n + cols - 1) / cols;
            for (int r = 0; r < rows; r++) {
                lv_obj_t *row = grid_row(grid);
                for (int cidx = 0; cidx < cols; cidx++) {
                    int i = r * cols + cidx;
                    if (i >= n) break;
                    ui_gen_screen_t ch = ui_gen_child(id, i);
                    const char *child_name = ui_gen_id_name(ch);
                    if (id == UI_GEN_DIAGNOSTICS && child_name &&
                        !strcmp(child_name, "diag_ai")) continue;
                    if (id == UI_GEN_NETWORK && child_name &&
                        (!strcmp(child_name, "diag_net_api") ||
                         !strcmp(child_name, "diag_net_ping") ||
                         !strcmp(child_name, "sys_api_endpoints") ||
                         !strcmp(child_name, "sys_api_rate") ||
                         !strcmp(child_name, "sys_api_clients"))) continue;
                    lv_obj_t *t = ui_fut_tile(row, section_icon(ch),
                                          screen_title(ch), NULL, false,
                                          nav_cb, (void *)(intptr_t)ch);
                    lv_obj_set_flex_grow(t, 1);
                    lv_obj_set_height(t, LV_PCT(100));
                }
            }
        }
    }

    add_footer(scr, id);
    return scr;
}

/* ======================= телеметрия: дашборд ======================= */

/* CAN передаёт измерения куба и колонны. Поля настроек режима —
 * уставки, поэтому не используем их в качестве показаний датчиков. */
static const char *const dash_captions[9][3] = {
    [0] = {"Куб", "Колонна", "Отобрано"},
    [1] = {"Куб", "Колонна", "Отобрано"},
    [2] = {"Куб", "Задано", "Уровень"},
    [3] = {"Куб", "Давление PT-506", "Уровень"},
    [4] = {"Колонна", "Расход", "Отобрано"},
    [5] = {"Куб", "Давление", "Расход"},
    [6] = {"Куб", "Колонна", "Отобрано"},
    [8] = {"Куб", "Задано", "Уровень"},
};

static bool valid_temp(float v)
{
    return isfinite(v) && v >= -20 && v <= 130;
}

static void temperature(lv_obj_t *label, float v)
{
    if (valid_temp(v)) set_text_if_changed(label, "%.1f °C", (double)v);
    else set_str_if_changed(label, "—");
}

static bool valid_power(const hmi_telemetry_t *tm)
{
    return tm && tm->link && isfinite(tm->p) && tm->p >= 0 && tm->p <= 100;
}

static void plot_sample(screen_ctx_t *c, const hmi_telemetry_t *tm)
{
    bool online = tm && tm->link;
    /* Равномерная ось времени: пропуски связи не соединяем линией. */
    lv_chart_set_next_value(c->chart, c->ser[0], online && valid_temp(tm->tc)
                            ? (lv_coord_t)lroundf(tm->tc * 10) : LV_CHART_POINT_NONE);
    lv_chart_set_next_value(c->chart, c->ser[1], online && valid_temp(tm->m)
                            ? (lv_coord_t)lroundf(tm->m * 10) : LV_CHART_POINT_NONE);
    lv_chart_set_next_value(c->chart, c->ser[2], valid_power(tm)
                            ? (lv_coord_t)lroundf(tm->p * 10) : LV_CHART_POINT_NONE);
}

static bool controls_allowed(const hmi_telemetry_t *tm)
{
    return tm && tm->link && !tm->estop_active && !tm->es &&
           !tm->actions_blocked && !tm->eq_lock_active;
}

static bool mode_matches(const hmi_telemetry_t *tm, int mode)
{
    return tm && ((!tm->run && !tm->pause) || running_mode(tm) == mode);
}

static void control_enabled(lv_obj_t *obj, bool enabled)
{
    if (enabled == !lv_obj_has_state(obj, LV_STATE_DISABLED)) return;
    lv_obj_t *label = lv_obj_get_child(obj, 0);
    if (enabled) {
        lv_obj_clear_state(obj, LV_STATE_DISABLED);
        if (label) lv_obj_clear_state(label, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(obj, LV_STATE_DISABLED);
        if (label) lv_obj_add_state(label, LV_STATE_DISABLED);
    }
}

static void dash_apply(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c) return;
    plot_sample(c, mode_matches(tm, c->mode) ? tm : NULL);
    bool allowed = controls_allowed(tm) && mode_matches(tm, c->mode);
    control_enabled(c->start_btn, allowed && !tm->run && !tm->pause);
    control_enabled(c->auto_btn, allowed);
    control_enabled(c->slider, allowed && valid_power(tm));
    if (controls_allowed(tm) && !mode_matches(tm, c->mode)) {
        int running = running_mode(tm);
        set_str_if_changed(c->status, running >= 0 ? mode_name(running) : "Режим неизвестен");
        c->controls_locked = true;
    } else if (!allowed) {
        set_str_if_changed(c->status, !tm || !tm->link ? "Нет связи" : "Блокировка");
        c->controls_locked = true;
    } else if (c->controls_locked) {
        set_str_if_changed(c->status, "Связь есть");
        c->controls_locked = false;
    }
    if (!tm || !tm->link || !mode_matches(tm, c->mode)) {
        for (int i = 0; i < 5; ++i) set_str_if_changed(c->lbl[i], "—");
        if (tm && tm->link) set_str_if_changed(c->lbl[3], "Другой режим");
        set_str_if_changed(c->lbl[2], "Мощность —");
        lv_obj_add_flag(c->slider, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    temperature(c->lbl[0], c->mode == 4 ? tm->m : tm->tc);
    switch (c->mode) {
    case 2: case 8:
        temperature(c->lbl[1], tm->ts);
        break;
    case 3:
        if (tm->pt506_bar >= 0 && tm->pt506_bar <= 10)
            set_text_if_changed(c->lbl[1], "%.2f бар", (double)tm->pt506_bar);
        else set_str_if_changed(c->lbl[1], "—");
        break;
    case 4: case 5:
        if (c->mode == 5) {
            if (isfinite(tm->baro) && tm->baro > 0)
                set_text_if_changed(c->lbl[1], "%.0f мбар", (double)tm->baro * 1000);
            else set_str_if_changed(c->lbl[1], "—");
        }
        lv_obj_t *flow = c->lbl[c->mode == 4 ? 1 : 4];
        if (isfinite(tm->flow) && tm->flow >= 0)
            set_text_if_changed(flow, "%.1f л/мин", (double)tm->flow);
        else set_str_if_changed(flow, "—");
        break;
    default:
        temperature(c->lbl[1], tm->m);
    }
    if (c->mode == 2 || c->mode == 3 || c->mode == 8) {
        if (tm->lv <= 100) set_text_if_changed(c->lbl[4], "%u %%", (unsigned)tm->lv);
        else set_str_if_changed(c->lbl[4], "—");
    } else if (c->mode != 5) {
        set_text_if_changed(c->lbl[4], "%lu мл", (unsigned long)tm->body);
    }
    char up[24];
    fmt_uptime(tm->elapsed, up, sizeof(up));
    set_text_if_changed(c->lbl[3], "%s · %s", stage_name(tm->stg), up);
    if (valid_power(tm)) {
        set_text_if_changed(c->lbl[2], "Мощность %.0f %%", (double)tm->p);
        lv_obj_clear_flag(c->slider, LV_OBJ_FLAG_HIDDEN);
        if (!lv_obj_has_state(c->slider, LV_STATE_PRESSED))
            lv_slider_set_value(c->slider, (int32_t)lroundf(tm->p), LV_ANIM_OFF);
    } else {
        set_str_if_changed(c->lbl[2], "Мощность —");
        lv_obj_add_flag(c->slider, LV_OBJ_FLAG_HIDDEN);
    }
}

static void dash_tick(lv_timer_t *t)
{
    dash_apply(t->user_data);
}

static void on_start(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!s_ctx || !controls_allowed(tm) || tm->run || tm->pause) return;
    char cmd[80];
    snprintf(cmd, sizeof(cmd), "{\"cmd\":\"start\",\"mode\":\"%s\"}",
             mode_can_key(s_ctx->mode));
    esp_err_t err = hmi_can_enqueue_cmd(cmd);
    set_status(err == ESP_OK ? "Старт в очереди" : "CAN занят");
}

static void on_stop(lv_event_t *e)
{
    (void)e;
    esp_err_t err = hmi_can_enqueue_cmd("{\"cmd\":\"stop\"}");
    set_status(err == ESP_OK ? "Стоп в очереди" : "CAN занят");
}

static void on_auto(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!controls_allowed(tm) || !mode_matches(tm, s_ctx->mode)) return;
    /* field 10 = auto_switch: автопереходы между стадиями */
    float v = 0;
    if (hmi_can_read_mode_field(s_ctx->mode, 10, &v) != ESP_OK) {
        set_status("Нет связи CAN: АВТО недоступно");
        return;
    }
    int next = v >= 0.5f ? 0 : 1;
    char json[96];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":10,"
             "\"value\":%d}", s_ctx->mode, next);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    set_status(err == ESP_OK ? "Авто в очереди" : "CAN занят");
}

static void on_power_slider(lv_event_t *e)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!s_ctx || !controls_allowed(tm) || !mode_matches(tm, s_ctx->mode) || !valid_power(tm)) return;
    lv_obj_t *s = lv_event_get_target(e);
    int v = (int)lv_slider_get_value(s);
    char json[64];
    snprintf(json, sizeof(json), "{\"cmd\":\"power\",\"value\":%d}", v);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    if (err == ESP_OK)
        set_status("В очереди: %d %%", v);
    else
        set_status("CAN занят (%s)", esp_err_to_name(err));
}

static lv_obj_t *create_dashboard(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    int mode = screen_mode(id);
    screen_ctx_t *c = ctx_create(id, mode_name(mode), &body);
    if (!c) return NULL;
    const int m = (mode == 7) ? 6 : mode;
    const char *const *cfg = dash_captions[m];

    /* Верхний ряд — три KPI-карточки как в макете (.kcard): подпись,
     * крупное значение и строка пояснения под ним. */
    lv_obj_t *top = tile_row(body, 96);
    lv_obj_set_style_pad_gap(top, 10, 0);
    kpi_tile(top, cfg[0], &c->lbl[0], &c->lbl[3], m == 4 ? C_CHART_STEAM : C_CHART_TEMP);
    kpi_tile(top, cfg[1], &c->lbl[1], NULL, (m == 0 || m == 1 || m == 6) ? C_CHART_STEAM : C_WHITE);
    kpi_tile(top, cfg[2], &c->lbl[4], NULL, C_WHITE);

    /* График на всю ширину: заголовок с легендой, линии и ось времени. */
    lv_obj_t *chart_card = ui_fut_panel(body);
    lv_obj_set_width(chart_card, LV_PCT(100));
    lv_obj_set_flex_grow(chart_card, 1);
    lv_obj_set_flex_flow(chart_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(chart_card, 8, 0);
    lv_obj_set_style_pad_gap(chart_card, 4, 0);
    lv_obj_clear_flag(chart_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *legend = tile_row(chart_card, 16);
    lv_obj_set_style_pad_gap(legend, 8, 0);
    lv_obj_t *lt = ui_fut_label(legend, "Последняя минута", &cyr_12, C_MUTED);
    lv_obj_set_flex_grow(lt, 1);
    legend_item(legend, "Куб, °C", C_CHART_TEMP);
    legend_item(legend, "Колонна, °C", C_CHART_STEAM);
    legend_item(legend, "Мощность, %", C_YELLOW);

    c->chart = lv_chart_create(chart_card);
    lv_obj_set_width(c->chart, LV_PCT(100));
    lv_obj_set_flex_grow(c->chart, 1);
    lv_chart_set_type(c->chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(c->chart, 61);
    lv_chart_set_range(c->chart, LV_CHART_AXIS_SECONDARY_Y, 0, 1000);
    lv_chart_set_range(c->chart, LV_CHART_AXIS_PRIMARY_Y, -200, 1300);
    lv_chart_set_div_line_count(c->chart, 4, 6);
    lv_obj_set_style_bg_opa(c->chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c->chart, 0, 0);
    lv_obj_set_style_pad_all(c->chart, 0, 0);
    lv_obj_set_style_line_width(c->chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(c->chart, 0, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(c->chart, lv_color_hex(UI_HMI_BORDER),
                                LV_PART_MAIN);
    c->ser[0] = lv_chart_add_series(c->chart, C_CHART_TEMP,
                                    LV_CHART_AXIS_PRIMARY_Y);
    c->ser[1] = lv_chart_add_series(c->chart, C_CHART_STEAM,
                                    LV_CHART_AXIS_PRIMARY_Y);
    c->ser[2] = lv_chart_add_series(c->chart, C_YELLOW,
                                    LV_CHART_AXIS_SECONDARY_Y);

    /* Ось времени под графиком, как .xaxis в макете. */
    lv_obj_t *axis = tile_row(chart_card, 12);
    static const char *AXIS[4] = { "-60 с", "-40 с", "-20 с", "сейчас" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *a = ui_fut_label(axis, AXIS[i], &cyr_12, C_MUTED);
        lv_obj_set_flex_grow(a, 1);
        lv_obj_set_style_text_align(a, i == 0 ? LV_TEXT_ALIGN_LEFT :
                                       (i == 3 ? LV_TEXT_ALIGN_RIGHT :
                                                 LV_TEXT_ALIGN_CENTER), 0);
    }

    /* Командная строка: те же АВТО/СТАРТ/СТОП и мощность, но в стиле
     * макета — одной полосой под графиком. */
    lv_obj_t *cmd = ui_fut_panel(body);
    lv_obj_set_width(cmd, LV_PCT(100));
    lv_obj_set_height(cmd, 62);
    lv_obj_set_style_pad_all(cmd, 8, 0);
    lv_obj_set_style_pad_gap(cmd, 14, 0);
    lv_obj_set_flex_flow(cmd, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cmd, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(cmd, LV_OBJ_FLAG_SCROLLABLE);

    c->auto_btn = cmd_btn(cmd, "Авто", on_auto, UI_HMI_PANEL_BG, UI_WHITE, 84);
    c->start_btn = cmd_btn(cmd, "Старт", on_start, UI_NEON_CYAN, UI_HMI_BG_DEEP, 96);


    lv_obj_t *pw = lv_obj_create(cmd);
    lv_obj_set_flex_grow(pw, 1);
    lv_obj_set_height(pw, LV_PCT(100));
    lv_obj_set_style_bg_opa(pw, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(pw, 0, 0);
    lv_obj_set_style_pad_all(pw, 0, 0);
    lv_obj_set_style_pad_gap(pw, 2, 0);
    lv_obj_set_flex_flow(pw, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(pw, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(pw, LV_OBJ_FLAG_SCROLLABLE);

    c->lbl[2] = ui_fut_label(pw, "МОЩНОСТЬ 0%", &cyr_12, C_YELLOW);
    lv_obj_set_width(c->lbl[2], LV_PCT(100));

    c->slider = lv_slider_create(pw);
    lv_obj_set_width(c->slider, LV_PCT(100));
    lv_obj_set_height(c->slider, 10);
    lv_slider_set_range(c->slider, 0, 100);
    lv_obj_set_style_bg_color(c->slider, lv_color_hex(UI_HMI_BORDER),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(c->slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(c->slider, C_YELLOW, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(c->slider, C_YELLOW, LV_PART_KNOB);
    lv_obj_set_style_border_color(c->slider, C_WHITE, LV_PART_KNOB);
    lv_obj_set_style_border_width(c->slider, 2, LV_PART_KNOB);
    lv_obj_set_style_pad_all(c->slider, 4, LV_PART_KNOB);
    lv_obj_set_ext_click_area(c->slider, 10);
    lv_obj_add_event_cb(c->slider, on_power_slider, LV_EVENT_RELEASED, NULL);

    c->status = ui_fut_label(cmd, "Связь есть", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, 150);
    lv_obj_set_style_text_align(c->status, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(c->status, LV_LABEL_LONG_DOT);

    cmd_btn(cmd, "СТОП", on_stop, UI_RED, UI_WHITE, 112);
    dash_apply(c);
    c->timer = lv_timer_create(dash_tick, 1000, c);
    return c->scr;
}

/* ======================= графики ======================= */

static void charts_apply(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !c->chart) return;
    if (tm && tm->link && !mode_matches(tm, c->mode)) {
        set_str_if_changed(c->status, "График приостановлен: на контроллере другой режим");
        tm = NULL;
    } else {
        set_str_if_changed(c->status, "Температура: -20…130 °C    ·    Мощность: 0…100 %    ·    Шаг 2 с");
    }
    plot_sample(c, tm);
    if (tm && tm->link && valid_temp(tm->tc))
        set_text_if_changed(c->lbl[0], "Куб: %.1f °C", (double)tm->tc);
    else set_str_if_changed(c->lbl[0], "Куб: —");
    if (tm && tm->link && valid_temp(tm->m))
        set_text_if_changed(c->lbl[1], "Колонна: %.1f °C", (double)tm->m);
    else set_str_if_changed(c->lbl[1], "Колонна: —");
    if (valid_power(tm))
        set_text_if_changed(c->lbl[2], "Мощность: %.0f %%", (double)tm->p);
    else set_str_if_changed(c->lbl[2], "Мощность: —");
}

static void charts_tick(lv_timer_t *t)
{
    charts_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_charts(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, mode_name(screen_mode(id)), &body);
    if (!c) return NULL;

    lv_obj_t *top = tile_row(body, 28);
    lv_obj_t *l0 = ui_fut_label(top, "—", &cyr_14, C_CHART_TEMP);
    lv_obj_set_flex_grow(l0, 1);
    lv_obj_t *l1 = ui_fut_label(top, "—", &cyr_14, C_CHART_STEAM);
    lv_obj_set_flex_grow(l1, 1);
    lv_obj_t *l2 = ui_fut_label(top, "—", &cyr_14, C_YELLOW);
    lv_obj_set_flex_grow(l2, 1);
    c->lbl[0] = l0;
    c->lbl[1] = l1;
    c->lbl[2] = l2;

    c->chart = lv_chart_create(body);
    lv_obj_set_width(c->chart, LV_PCT(100));
    lv_obj_set_flex_grow(c->chart, 1);
    lv_chart_set_type(c->chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(c->chart, 61);
    lv_chart_set_range(c->chart, LV_CHART_AXIS_SECONDARY_Y, 0, 1000);
    lv_chart_set_range(c->chart, LV_CHART_AXIS_PRIMARY_Y, -200, 1300);
    lv_chart_set_div_line_count(c->chart, 6, 5);
    lv_obj_set_style_line_color(c->chart, lv_color_hex(UI_HMI_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_all(c->chart, 6, 0);
    lv_obj_set_style_line_width(c->chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(c->chart, 0, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(c->chart, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(c->chart, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_text_font(c->chart, &cyr_12, 0);

    c->ser[0] = lv_chart_add_series(c->chart, C_CHART_TEMP, LV_CHART_AXIS_PRIMARY_Y);
    c->ser[1] = lv_chart_add_series(c->chart, C_CHART_STEAM, LV_CHART_AXIS_PRIMARY_Y);
    c->ser[2] = lv_chart_add_series(c->chart, C_YELLOW, LV_CHART_AXIS_SECONDARY_Y);

    lv_obj_t *axis = tile_row(body, 20);
    static const char *ticks[] = {"-2 мин", "-90 с", "-60 с", "-30 с", "Сейчас"};
    for (int i = 0; i < 5; ++i) {
        lv_obj_t *tick = ui_fut_label(axis, ticks[i], &cyr_14, C_MUTED);
        lv_obj_set_flex_grow(tick, i == 0 || i == 4 ? 1 : 2);
        lv_obj_set_style_text_align(tick, i == 0 ? LV_TEXT_ALIGN_LEFT :
                                    i == 4 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, 0);
    }
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    c->lbl[3] = c->status;
    charts_apply(c);
    c->timer = lv_timer_create(charts_tick, 2000, c);
    return c->scr;
}

/* ======================= журналы ======================= */

static void journal_load(screen_ctx_t *c)
{
    if (!c || !c->lbl[0] || !c->lbl[1]) return;

    char *buf = (char *)malloc(12000);
    if (!buf) {
        lv_label_set_text(c->lbl[1], "Недостаточно памяти для чтения файла");
        return;
    }
    size_t n = 0;
    if (hmi_storage_sd_ready()) {
        n = hmi_storage_read_file(c->sel, buf, 11999);
    }
    buf[n] = '\0';

    char info[160];
    if (!hmi_storage_sd_ready()) {
        snprintf(info, sizeof(info), "SD не найдена · %s", c->sel);
        set_lbl(c->lbl[0], info, C_ORANGE);
        lv_label_set_text(c->lbl[1],
            "Файловая система недоступна. Проверьте карту TF и нажмите ОБНОВИТЬ.");
    } else if (n == 0) {
        snprintf(info, sizeof(info), "0 байт · %s", c->sel);
        set_lbl(c->lbl[0], info, C_YELLOW);
        set_text_if_changed(c->lbl[1],
            "Файл пуст или ещё не создан: %s\nЗаписи появятся после первых "
            "операций, аварий или обмена по CAN.", c->sel);
    } else {
        unsigned lines = 0;
        for (size_t i = 0; i < n; i++) if (buf[i] == '\n') lines++;
        snprintf(info, sizeof(info), "%u байт · %u строк · %s",
                 (unsigned)n, lines, c->sel);
        set_lbl(c->lbl[0], info, C_GREEN);
        const char *tail = buf;
        if (n > 7000) tail = buf + (n - 7000);
        lv_label_set_text(c->lbl[1], tail);
    }
    free(buf);
}

static void on_journal_refresh(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    journal_load(s_ctx);
    set_status("Журнал перечитан");
}

static void on_journal_snapshot(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    char *buf = (char *)malloc(9000);
    if (!buf) return;
    size_t n = hmi_storage_read_file(s_ctx->sel, buf, 8999);
    bool ok = n > 0 &&
        hmi_storage_write_file(HMI_SD_MOUNT_POINT "/logs/journal_snapshot.txt",
                               buf, n);
    free(buf);
    set_status(ok ? "Снимок записан: /sdcard/logs/journal_snapshot.txt"
                  : "Не удалось прочитать/записать журнал");
}

static lv_obj_t *create_journal(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЖУРНАЛ", &body);
    if (!c) return NULL;
    snprintf(c->sel, sizeof(c->sel), "%s", HMI_SD_MOUNT_POINT "/logs/events.csv");

    lv_obj_t *top = card(body, NULL, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, 34);
    lv_obj_set_style_pad_all(top, 6, 0);
    row_item(top, "Файл", "—", C_MUTED, &c->lbl[0]);
    lv_obj_set_height(c->lbl[0], 22);

    lv_obj_t *sp = scroll_panel(body);
    lv_obj_t *txt = ui_fut_label(sp, "Чтение журнала...", &cyr_14, C_WHITE);
    lv_obj_set_width(txt, LV_PCT(100));
    lv_label_set_long_mode(txt, LV_LABEL_LONG_WRAP);
    c->lbl[1] = txt;

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_journal_refresh, NULL, 0x2A6E3B);
    action_btn(acts, "СНИМОК", on_journal_snapshot, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    journal_load(c);
    c->timer = lv_timer_create((lv_timer_cb_t)NULL, 1000, c);
    if (c->timer) { lv_timer_del(c->timer); c->timer = NULL; }
    return c->scr;
}

/* ======================= аварии ======================= */

static lv_obj_t *s_alarm_reset_all;

static void alarms_apply(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;

    set_lbl(c->lbl[0], tm->estop_active ? "АКТИВЕН" : "OK",
            tm->estop_active ? C_RED : C_GREEN);
    set_lbl(c->lbl[1],
            tm->overflow_latched ? "ЗАЩЁЛКА" :
            tm->volume_overflow ? "ПЕРЕПОЛНЕНИЕ" : "OK",
            (tm->overflow_latched || tm->volume_overflow) ? C_RED : C_GREEN);
    set_lbl(c->lbl[2], tm->flood_active ? "АКТИВЕН" : "OK",
            tm->flood_active ? C_ORANGE : C_GREEN);
    if (tm->eq_lock_active) {
        set_text_if_changed(c->lbl[3], "ФАЗА %u", (unsigned)tm->eq_lock_phase);
        lv_obj_set_style_text_color(c->lbl[3], C_YELLOW, 0);
    } else {
        set_lbl(c->lbl[3], "IDLE", C_WHITE);
    }
    set_lbl(c->lbl[4], tm->volume_guard_active ? "АКТИВЕН" : "OK",
            tm->volume_guard_active ? C_YELLOW : C_GREEN);
    set_lbl(c->lbl[5], tm->volume_no_flow ? "НЕТ ПОТОКА" : "OK",
            tm->volume_no_flow ? C_YELLOW : C_GREEN);
    set_lbl(c->lbl[6], tm->link ? "ЕСТЬ" : "НЕТ",
            tm->link ? C_GREEN : C_ORANGE);
    set_lbl(c->lbl[7], hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
            hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
    const char *why = (tm->reason[0] ? tm->reason : "—");
    set_lbl(c->lbl[8], why, tm->reason[0] ? C_ORANGE : C_MUTED);

    if (s_alarm_reset_all) {
        if (tm->es || tm->bench_mode || tm->estop_active)
            lv_obj_add_state(s_alarm_reset_all, LV_STATE_DISABLED);
        else
            lv_obj_clear_state(s_alarm_reset_all, LV_STATE_DISABLED);
    }
}

static void alarms_tick(lv_timer_t *t)
{
    alarms_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_alarms(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "АВАРИИ", &body);
    if (!c) return NULL;

    lv_obj_t *left = card(body, "АКТИВНЫЕ СОСТОЯНИЯ", 1);
    lv_obj_set_width(left, LV_PCT(100));
    lv_obj_set_flex_grow(left, 1);
    static const char *names[] = {
        "E-STOP", "Переполнение", "Флуд (flood)", "Блокировка EQ",
        "Объёмный гард", "Нет потока", "Связь CAN", "SD-карта", "Причина",
    };
    for (int i = 0; i < 9; i++) {
        row_item(left, names[i], "—",
                 i < 8 ? C_GREEN : C_MUTED, &c->lbl[i]);
    }

    c->status = ui_fut_label(body,
        "Пороговые состояния приходят из телеметрии контроллера",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СБРОС ПЕРЕПОЛНЕНИЯ", on_overflow_reset, NULL, 0x8A6B16);
    s_alarm_reset_all = action_btn(acts, "СБРОС АВАРИЙ", on_safety_reset, NULL,
                                   0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    alarms_apply(c);
    c->timer = lv_timer_create(alarms_tick, 1000, c);
    return c->scr;
}

/* ======================= отчёт ======================= */

static void report_apply(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    hmi_wifi_status_t wifi;
    hmi_wifi_get_status(&wifi);
    if (!c || !tm) return;

    char up[24];
    fmt_uptime(tm->elapsed, up, sizeof(up));
    lv_label_set_text(c->lbl[0], up);
    lv_label_set_text_fmt(c->lbl[1], "%.1f / %.1f °C",
                          (double)tm->tc, (double)tm->ts);
    lv_label_set_text_fmt(c->lbl[2], "%.0f%% · %.2f л/мин",
                          (double)tm->p, (double)tm->flow);
    lv_label_set_text_fmt(c->lbl[3], "%lu / %lu / %lu мл",
                          (unsigned long)tm->heads,
                          (unsigned long)tm->body,
                          (unsigned long)tm->tails);
    lv_label_set_text_fmt(c->lbl[4], "%lu / %lu",
                          (unsigned long)tm->frames,
                          (unsigned long)tm->rx_err);
    lv_label_set_text_fmt(c->lbl[5], "%lu КБ",
                          (unsigned long)(tm->heap / 1024u));
    set_lbl(c->lbl[6], hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
            hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
    set_lbl(c->lbl[7], wifi.connected ? "ПОДКЛЮЧЕН" :
            wifi.ap_mode ? "AP" : "НЕТ",
            wifi.connected ? C_GREEN : (wifi.ap_mode ? C_YELLOW : C_ORANGE));
    set_lbl(c->lbl[8], hmi_data_service_ready() ? "РАБОТАЕТ" : "НЕТ",
            hmi_data_service_ready() ? C_GREEN : C_ORANGE);
}

static void report_tick(lv_timer_t *t)
{
    report_apply((screen_ctx_t *)t->user_data);
}

static void on_report_save(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!s_ctx || !tm) return;
    char line[256];
    snprintf(line, sizeof(line),
             "%lu,%s,%lu,%lu,%lu,%.2f,%.2f,%.0f,%lu,%lu,%lu,%.2f,%.0f",
             (unsigned long)(esp_timer_get_time() / 1000000ULL),
             mode_can_key(s_ctx->mode),
             (unsigned long)tm->elapsed,
             (unsigned long)tm->heads, (unsigned long)tm->body,
             (double)tm->tc, (double)tm->ts, (double)tm->p,
             (unsigned long)tm->frames, (unsigned long)tm->rx_err,
             (unsigned long)(tm->heap / 1024u), (double)tm->flow,
             (double)tm->scale_ml);
    bool ok = hmi_storage_append_line(HMI_SD_MOUNT_POINT "/logs/report.csv", line);
    set_status(ok ? "Отчёт добавлен: /sdcard/logs/report.csv"
                  : "Не удалось записать отчёт (SD)");
}

static void on_report_refresh(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    report_apply(s_ctx);
    set_status("Данные отчёта обновлены");
}

static lv_obj_t *create_report(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ОТЧЁТ", &body);
    if (!c) return NULL;

    lv_obj_t *tiles = tile_row(body, 72);
    kpi_tile(tiles, "НАРАБОТКА", &c->lbl[0], NULL, C_CYAN);
    kpi_tile(tiles, "ТЕМПЕРАТУРА", &c->lbl[1], NULL, C_WHITE);
    kpi_tile(tiles, "МОЩНОСТЬ / ПОТОК", &c->lbl[2], NULL, C_GREEN);

    lv_obj_t *card1 = card(body, "ИТОГИ СЕССИИ", 1);
    lv_obj_set_width(card1, LV_PCT(100));
    row_item(card1, "Головы / тело / хвосты", "—", C_WHITE, &c->lbl[3]);
    row_item(card1, "CAN кадры / ошибки", "—", C_WHITE, &c->lbl[4]);
    row_item(card1, "Свободный heap", "—", C_WHITE, &c->lbl[5]);
    row_item(card1, "SD-карта", "—", C_WHITE, &c->lbl[6]);
    row_item(card1, "Wi-Fi", "—", C_WHITE, &c->lbl[7]);
    row_item(card1, "HTTP API", "—", C_WHITE, &c->lbl[8]);

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СОХРАНИТЬ ОТЧЁТ", on_report_save, NULL, 0x1D6B3A);
    action_btn(acts, "ОБНОВИТЬ", on_report_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->status = ui_fut_label(body, "CSV: /sdcard/logs/report.csv",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    report_apply(c);
    c->timer = lv_timer_create(report_tick, 1000, c);
    return c->scr;
}

/* ======================= параметры режима ======================= */

static const char *PF_NAME[11] = {
    "Мощность, %", "Отбор, мл/мин", "Т куба, °C", "Т колонны, °C",
    "dT, °C", "Стабилизация, с", "Головы, мин", "Головы, мл",
    "Тело, мл", "Конец, °C", "Автопереход",
};
static const float PF_MIN[11] = {
    0, 0, -50, -50, 0, 0, 0, 0, 0, -50, 0
};
static const float PF_MAX[11] = {
    100, 65535, 300, 300, 100, 65535, 65535, 1000000, 1000000, 300, 1
};
static const int PF_DEC[11] = {
    0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0
};

/* B3: имена полей зависят от режима (field 2/3 означают разное). */
static const char *param_name(int mode, int field)
{
    if (field < 0 || field >= 11) return "—";
    switch (mode) {
    case 1: /* ректификация */
        if (field == 2) return "T куба, °C";
        if (field == 3) return "T верха колонны, °C";
        if (field == 4) return "dT (качество), °C";
        break;
    case 2: /* пивоварня */
        if (field == 2) return "T затора, °C";
        if (field == 3) return "T рубашки, °C";
        break;
    case 3: /* ПВК */
        if (field == 3) return "T рубашки, °C";
        break;
    case 4: /* НБК */
        if (field == 3) return "T колонны, °C";
        break;
    case 5: /* вакуум */
        if (field == 3) return "T колонны, °C";
        break;
    case 6: /* двойная / Габриэль */
        if (field == 2) return "T ступени 1, °C";
        if (field == 3) return "T ступени 2, °C";
        break;
    case 8: /* брожение */
        if (field == 2) return "T сусла, °C";
        if (field == 3) return "T среды, °C";
        break;
    default:
        break;
    }
    return PF_NAME[field];
}

static void param_show(screen_ctx_t *c, int i)
{
    if (!c || i < 0 || i >= 11 || !c->lbl[i]) return;
    lv_label_set_text_fmt(c->lbl[i], "%.*f", PF_DEC[i],
                          (double)c->pf_val[i]);
}

static void on_param_applied(float v, void *ud)
{
    int i = (int)(intptr_t)ud;
    screen_ctx_t *c = s_ctx;
    if (!c || i < 0 || i >= 11) return;
    c->pf_val[i] = v;
    param_show(c, i);

    char json[160];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,"
             "\"value\":%.*f}", c->mode, i, PF_DEC[i], (double)v);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    if (err == ESP_OK) set_status("%s = %.*f отправлено",
                                  param_name(c->mode, i),
                                  PF_DEC[i], (double)v);
    else set_status("Очередь CAN занята (%s)", esp_err_to_name(err));
}

static void on_param_edit(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx || i < 0 || i >= 11) return;
    ui_fut_edit_value(param_name(s_ctx->mode, i), s_ctx->pf_val[i], PF_MIN[i], PF_MAX[i],
                      PF_DEC[i], "", on_param_applied, (void *)(intptr_t)i);
}

static void params_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    int i = c->aux;
    c->aux = (c->aux + 1) % 11;
    float v = 0;
    if (hmi_can_read_mode_field(c->mode, i, &v) == ESP_OK) {
        c->pf_val[i] = v;
        param_show(c, i);
        if (i == 10 && c->sw_auto) {
            if (v >= 0.5f) lv_obj_add_state(c->sw_auto, LV_STATE_CHECKED);
            else lv_obj_clear_state(c->sw_auto, LV_STATE_CHECKED);
        }
        if (i == 10) set_status("Значения прочитаны с контроллера");
    } else if (i == 0) {
        set_status("Нет ответа CAN: показаны последние известные значения");
    }
}

static void on_params_read(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    s_ctx->aux = 0;
    set_status("Чтение параметров режима...");
}

static void on_params_reset(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    char json[80];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"mode_settings_reset\",\"mode\":%d}", s_ctx->mode);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    set_status(err == ESP_OK ? "Сброс настроек режима отправлен"
                             : "Очередь CAN занята (%s)",
               esp_err_to_name(err));
}

static void on_auto_switch(lv_event_t *e)
{
    if (!s_ctx) return;
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    char json[96];
    snprintf(json, sizeof(json),
             "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":10,"
             "\"value\":%d}", s_ctx->mode, on ? 1 : 0);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    set_status(err == ESP_OK ? (on ? "Автопереходы включены"
                                   : "Автопереходы выключены")
                             : "Очередь CAN занята (%s)",
               esp_err_to_name(err));
}

static void params_fill(screen_ctx_t *c, lv_obj_t *body, bool embedded)
{
    lv_obj_t *grid = lv_obj_create(body);
    lv_obj_set_width(grid, LV_PCT(100));
    if (embedded) {
        /* В вкладке настроек высоты меньше: строки держат свой размер,
         * а контент прокручивается — иначе верхние карточки обрезаны. */
        lv_obj_set_height(grid, LV_SIZE_CONTENT);
    } else {
        lv_obj_set_flex_grow(grid, 1);
    }
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, embedded ? 4 : 6, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *row = NULL;
    for (int i = 0; i < 11; i++) {
        if (i % 3 == 0) {
            row = lv_obj_create(grid);
            lv_obj_set_width(row, LV_PCT(100));
            if (embedded) lv_obj_set_height(row, 46);
            else lv_obj_set_flex_grow(row, 1);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_all(row, 0, 0);
            lv_obj_set_style_pad_gap(row, 6, 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(row, 0, 0);
            lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        }
        lv_obj_t *cell = ui_fut_panel(row);
        lv_obj_set_flex_grow(cell, 1);
        lv_obj_set_height(cell, LV_PCT(100));
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_all(cell, 6, 0);
        lv_obj_set_style_pad_gap(cell, 2, 0);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(cell, on_param_edit, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
        lv_obj_t *cap = ui_fut_label(cell, param_name(c->mode, i), &cyr_12, C_MUTED);
        lv_obj_set_width(cap, LV_PCT(100));
        lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);
        lv_obj_t *val = ui_fut_label(cell, "—", &cyr_18, C_CYAN);
        lv_obj_set_width(val, LV_PCT(100));
        c->lbl[i] = val;
        c->pf_val[i] = PF_MIN[i];
    }

    lv_obj_t *swrow = lv_obj_create(body);
    lv_obj_set_width(swrow, LV_PCT(100));
    lv_obj_set_height(swrow, 36);
    lv_obj_set_style_bg_opa(swrow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(swrow, 0, 0);
    lv_obj_set_style_pad_all(swrow, 0, 0);
    lv_obj_set_style_pad_gap(swrow, 8, 0);
    lv_obj_set_flex_flow(swrow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(swrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *swl = ui_fut_label(swrow, "АВТОПЕРЕХОДЫ", &cyr_14, C_WHITE);
    lv_obj_set_flex_grow(swl, 1);
    c->sw_auto = lv_switch_create(swrow);
    lv_obj_set_size(c->sw_auto, 64, 32);
    lv_obj_add_event_cb(c->sw_auto, on_auto_switch, LV_EVENT_VALUE_CHANGED,
                        NULL);

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЧИТАТЬ", on_params_read, NULL, 0x2A6E3B);
    action_btn(acts, "СБРОС", on_params_reset, NULL, 0x8A6B16);
    if (!embedded)
        action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->status = ui_fut_label(body, "Чтение параметров с контроллера...",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    for (int i = 0; i < 11; i++) param_show(c, i);
}

static lv_obj_t *create_params(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, mode_name(screen_mode(id)), &body);
    if (!c) return NULL;
    params_fill(c, body, false);
    c->timer = lv_timer_create(params_tick, 250, c);
    return c->scr;
}

/* ======================= оборудование / пределы ======================= */

/* ======================= оборудование (§5) ======================= */

#define EQ_N 22
#define EQ_ROW_H 48

typedef struct {
    const char *name;
    bool actuator;
} eq_ch_t;

static const eq_ch_t EQ_CH[EQ_N] = {
    { "ТЭН основной (Loncont LSA, GPIO38)", true },
    { "ТЭН разгона, 3-фазное SSR (GPA6)", true },
    { "Клапан «Головы» (GPA0)", true },
    { "Клапан «Тело» (GPA1)", true },
    { "Клапан «Хвосты» (GPA2)", true },
    { "Мешалка (GPA3)", true },
    { "Насос охлаждения (GPA4)", true },
    { "Насос флегмы (GPA5)", true },
    { "Дозатор отбора / подачи (шаговик)", true },
    { "Резерв (GPA7)", true },
    { "T куба (DS18B20)", false },
    { "T колонны / доп. канал", false },
    { "T пара / рубашки (уставка)", false },
    { "Диоптр захлёба (XKC, GPB0)", false },
    { "Приёмная ёмкость (GPB1)", false },
    { "Поплавок флегмы (GPB2)", false },
    { "Давление рубашки PT-506", false },
    { "Давление куба XGZP6897D", false },
    { "Напряжение фаз ZMPT ×3", false },
    { "Весы HX711", false },
    { "Связь CAN", false },
    { "SD-карта", false },
};

static int s_eq_test_left;

static uint32_t eq_default_mask(int mode)
{
    uint32_t m = (1u << 10) | (1u << 11) | (1u << 20) | (1u << 21);
    switch (mode) {
    case 0: /* дистилляция */
        m |= (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4) |
             (1u << 7) | (1u << 12) | (1u << 17) | (1u << 19);
        break;
    case 1: /* ректификация */
        m |= (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4) |
             (1u << 7) | (1u << 12) | (1u << 19);
        break;
    case 2: /* пивоварня */
        m |= (1u << 0) | (1u << 5) | (1u << 6) |
             (1u << 12) | (1u << 14) | (1u << 19);
        break;
    case 3: /* ПВК */
        m |= (1u << 0) | (1u << 3) | (1u << 12) |
             (1u << 14) | (1u << 16);
        break;
    case 4: /* НБК */
        m |= (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) |
             (1u << 4) | (1u << 8) | (1u << 14);
        break;
    case 5: /* вакуум */
        m |= (1u << 0) | (1u << 3) | (1u << 12) |
             (1u << 14) | (1u << 17);
        break;
    case 6: /* двойная */
        m |= (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4) |
             (1u << 7) | (1u << 19);
        break;
    case 8: /* брожение */
        m |= (1u << 0) | (1u << 5) | (1u << 6) |
             (1u << 12) | (1u << 14);
        break;
    default:
        m |= (1u << 0);
        break;
    }
    return m;
}

static uint32_t eq_mask_load(int mode)
{
    eq_cfg_t cfg = {0};
    char key[8];
    snprintf(key, sizeof(key), "eq_%d", mode);
    nvs_handle_t h;
    if (nvs_open("hmicfg", NVS_READONLY, &h) != ESP_OK)
        return eq_default_mask(mode);
    size_t len = sizeof(cfg);
    esp_err_t err = nvs_get_blob(h, key, &cfg, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(cfg) || cfg.magic != EQ_CFG_MAGIC)
        return eq_default_mask(mode);
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)&cfg,
                                    offsetof(eq_cfg_t, crc));
    if (crc != cfg.crc)
        return eq_default_mask(mode);
    return cfg.mask;
}

static bool eq_mask_store(int mode, uint32_t mask)
{
    if (mode < 0 || mode > 8) return false;
    ui_state_job_t j = {
        .kind = UI_ST_EQ,
        .mode = (int8_t)mode,
        .mask = mask,
    };
    ui_state_post(&j);
    return true;
}

static void eq_save_sd(int mode, uint32_t mask)
{
    if (!hmi_storage_sd_ready()) return;
    char dir[128];
    snprintf(dir, sizeof(dir), HMI_SD_MOUNT_POINT "/config/mode_%s",
             mode_can_key(mode));
    mkdir(HMI_SD_MOUNT_POINT "/config", 0775);
    mkdir(dir, 0775);

    cJSON *root = cJSON_CreateObject();
    if (!root) return;
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddStringToObject(root, "mode", mode_can_key(mode));
    cJSON_AddNumberToObject(root, "mask", (double)mask);
    cJSON *arr = cJSON_AddArrayToObject(root, "channels");
    for (int i = 0; i < EQ_N; i++)
        if (mask & (1u << i))
            cJSON_AddItemToArray(arr, cJSON_CreateString(EQ_CH[i].name));
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!txt) return;
    char path[160];
    snprintf(path, sizeof(path), "%s/equipment.json", dir);
    hmi_storage_write_file(path, txt, strlen(txt));
    cJSON_free(txt);
}

static void eq_report_saved(int mode)
{
    char tbuf[16] = "—";
    time_t now = time(NULL);
    if (now > 1600000000) {
        struct tm tmv;
        if (localtime_r(&now, &tmv) != NULL)
            strftime(tbuf, sizeof(tbuf), "%H:%M:%S", &tmv);
    }
    set_status("Сохранено в режим %s · %s", mode_name(mode), tbuf);
}

static void eq_test_finish(bool show_result)
{
    int ch = s_eq_test_ch;
    if (s_eq_test_timer) lv_timer_del(s_eq_test_timer);
    s_eq_test_timer = NULL;
    if (show_result && s_eq_test_lbl) lv_label_set_text(s_eq_test_lbl, "Тест");
    s_eq_test_lbl = NULL;
    s_test_owner = NULL;
    s_eq_test_ch = -1;
    if (ch < 0) return;
    esp_err_t err = hmi_can_test_output(ch, 0);
    if (show_result)
        set_status(err == ESP_OK ? "Контроллер подтвердил низкий уровень выхода" :
                                  "Отключение не подтверждено. Проверьте оборудование");
}

static void eq_test_tick(lv_timer_t *t)
{
    if (s_ctx != s_test_owner) { eq_test_finish(false); return; }
    if (s_eq_test_ch < 0) {
        eq_test_finish(true);
        set_status("Подтверждение отменено");
    } else if (--s_eq_test_left > 0) {
        lv_label_set_text_fmt(s_eq_test_lbl, "Стоп %d", s_eq_test_left);
    } else {
        eq_test_finish(true);
    }
}

static void on_eq_test(lv_event_t *e)
{
    int ch = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx || !can_hmi_test_supported(ch)) return;
    if (s_eq_test_ch >= 0) { eq_test_finish(true); return; }
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!controls_allowed(tm) || !tm->sa || tm->bench_mode || tm->run || tm->pause ||
        tm->flood_active || tm->p > 0) {
        if (s_eq_test_timer) eq_test_finish(true);
        set_status("Нет связи или действует блокировка");
        return;
    }
    lv_obj_t *lbl = lv_obj_get_child(lv_event_get_target(e), 0);
    if (!s_eq_test_timer || s_eq_test_lbl != lbl) {
        if (s_eq_test_timer) eq_test_finish(true);
        s_eq_test_timer = lv_timer_create(eq_test_tick, 5000, NULL);
        if (!s_eq_test_timer) { set_status("Недостаточно памяти"); return; }
        s_test_owner = s_ctx;
        s_eq_test_lbl = lbl;
        lv_label_set_text(lbl, "Пуск?");
        set_status("Сервисный режим: повторное касание включит выход на 3 с");
        return;
    }
    esp_err_t err = hmi_can_test_output(ch, 3000);
    if (err != ESP_OK) {
        eq_test_finish(true);
        if (err == ESP_ERR_TIMEOUT || err == ESP_ERR_INVALID_RESPONSE) {
            esp_err_t off = hmi_can_test_output(ch, 0);
            set_status(off == ESP_OK ? "Пуск не подтверждён. Выход выключен" :
                                      "Нет подтверждения. Проверьте выход и версию контроллера");
        } else set_status("Тест отклонён. Проверьте сервисный режим и оборудование");
        return;
    }
    s_eq_test_left = 3;
    s_eq_test_ch = ch;
    lv_label_set_text(lbl, "Стоп 3");
    lv_timer_set_period(s_eq_test_timer, 1000);
    lv_timer_reset(s_eq_test_timer);
    set_status("Сигнал на выходе подтверждён. Проверьте работу механизма");
}

static void on_eq_check(lv_event_t *e)
{
    int ch = (int)(intptr_t)lv_event_get_user_data(e);
    screen_ctx_t *c = s_ctx;
    if (!c || ch < 0 || ch >= EQ_N) return;
    lv_obj_t *cb = lv_event_get_target(e);
    bool on = lv_obj_has_state(cb, LV_STATE_CHECKED);
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!on && EQ_CH[ch].actuator && tm && tm->run) {
        lv_obj_add_state(cb, LV_STATE_CHECKED);
        set_status("Снимите канал после остановки процесса");
        return;
    }
    if (on) c->eq_mask |= (1u << ch);
    else c->eq_mask &= ~(1u << ch);
    bool ok = eq_mask_store(c->mode, c->eq_mask);
    eq_save_sd(c->mode, c->eq_mask);
    if (ok) eq_report_saved(c->mode);
    else set_status("Не удалось сохранить настройку в NVS");
}

static lv_obj_t *s_eq_src_dd;

static void eq_sync_checks(screen_ctx_t *c)
{
    if (!c) return;
    for (int i = 0; i < EQ_N; i++) {
        if (!c->eq_cb[i]) continue;
        if (c->eq_mask & (1u << i))
            lv_obj_add_state(c->eq_cb[i], LV_STATE_CHECKED);
        else
            lv_obj_clear_state(c->eq_cb[i], LV_STATE_CHECKED);
    }
}

static void eq_apply_mask(screen_ctx_t *c, uint32_t mask)
{
    if (!c) return;
    c->eq_mask = mask;
    bool ok = eq_mask_store(c->mode, mask);
    eq_save_sd(c->mode, mask);
    eq_sync_checks(c);
    if (ok) eq_report_saved(c->mode);
    else set_status("Не удалось сохранить настройку в NVS");
}

static void on_eq_default(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    eq_apply_mask(s_ctx, eq_default_mask(s_ctx->mode));
}

static void on_eq_copy(lv_event_t *e)
{
    (void)e;
    if (!s_ctx || !s_eq_src_dd) return;
    static const int modes[8] = { 0, 1, 2, 3, 4, 5, 6, 8 };
    uint16_t sel = lv_dropdown_get_selected(s_eq_src_dd);
    if (sel > 7) sel = 0;
    int src = modes[sel];
    if (src == s_ctx->mode) {
        set_status("Этот же режим — набор не изменён");
        return;
    }
    eq_apply_mask(s_ctx, eq_mask_load(src));
    set_status("Скопировано из режима %s (на HMI)", mode_name(src));
}

static void eq_update_data(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;

#define EQV(ch, txt, col) \
    do { if (c->lbl[(ch)]) set_lbl(c->lbl[(ch)], (txt), (col)); } while (0)
    char buf[48];
    bool link = tm->link;

    snprintf(buf, sizeof(buf), "%.0f %%",
             (double)(tm->lsa_pwm > 0 ? tm->lsa_pwm : tm->p));
    EQV(0, link ? buf : "нет данных", link ? C_GREEN : C_ORANGE);
    // Накопленный объём и расход не показывают состояние привода.
    for (int ch = 1; ch <= 8; ++ch)
        EQV(ch, link && ch == s_eq_test_ch ? "Тест" : "нет данных", C_MUTED);

    snprintf(buf, sizeof(buf), "%.1f °C", (double)tm->tc);
    EQV(10, link ? buf : "нет данных", link ? C_WHITE : C_ORANGE);
    snprintf(buf, sizeof(buf), "%.1f °C", (double)tm->m);
    EQV(11, link ? buf : "нет данных", link ? C_WHITE : C_ORANGE);
    snprintf(buf, sizeof(buf), "%.1f °C", (double)tm->ts);
    EQV(12, link ? buf : "нет данных", link ? C_WHITE : C_ORANGE);
    EQV(13, "нет данных", C_MUTED);
    snprintf(buf, sizeof(buf), "%u %%", (unsigned)tm->lv);
    EQV(14, link ? buf : "нет данных", link ? C_WHITE : C_ORANGE);
    EQV(15, "нет данных", C_MUTED);
    bool pt_ok = tm->pt506_bar >= 0 && tm->pt506_bar <= 10;
    snprintf(buf, sizeof(buf), "%.2f бар", (double)tm->pt506_bar);
    EQV(16, link && pt_ok ? buf : "нет данных",
        link && pt_ok ? C_WHITE : C_ORANGE);
    snprintf(buf, sizeof(buf), "%.1f кПа", (double)tm->xgzp_kpa);
    EQV(17, link ? buf : "нет данных", link ? C_WHITE : C_ORANGE);
    if (!link || tm->zmpt_fault) {
        EQV(18, "ошибка", C_ORANGE);
    } else {
        snprintf(buf, sizeof(buf), "%.0f/%.0f/%.0f В", (double)tm->zmpt_v1,
                 (double)tm->zmpt_v2, (double)tm->zmpt_v3);
        EQV(18, buf, C_WHITE);
    }
    snprintf(buf, sizeof(buf), "%.0f г · %.0f мл", (double)tm->scale_g,
             (double)tm->scale_ml);
    EQV(19, tm->scale_ready ? buf : "нет данных",
        tm->scale_ready ? C_WHITE : C_ORANGE);
    snprintf(buf, sizeof(buf), "%lu кадров", (unsigned long)tm->frames);
    EQV(20, link ? buf : "нет связи", link ? C_GREEN : C_ORANGE);
    EQV(21, hmi_storage_sd_ready() ? "готова" : "нет",
        hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
#undef EQV

    bool allowed = link && tm->sa && !tm->estop_active &&
                   !tm->actions_blocked && !tm->bench_mode &&
                   !tm->run && !tm->pause;
    for (int i = 0; i < EQ_N; i++) {
        if (!c->eq_tbtn[i]) continue;
        if (i == s_eq_test_ch || (allowed && s_eq_test_ch < 0)) lv_obj_clear_state(c->eq_tbtn[i], LV_STATE_DISABLED);
        else lv_obj_add_state(c->eq_tbtn[i], LV_STATE_DISABLED);
    }
}

static void equipment_tick(lv_timer_t *t)
{
    eq_update_data((screen_ctx_t *)t->user_data);
}

static lv_obj_t *eq_header_row(lv_obj_t *parent)
{
    lv_obj_t *r = tile_row(parent, 24);
    lv_obj_t *a = ui_fut_label(r, "КАНАЛ", &cyr_12, C_MUTED);
    lv_obj_set_flex_grow(a, 1);
    lv_obj_t *b = ui_fut_label(r, "ДАННЫЕ", &cyr_12, C_MUTED);
    lv_obj_set_width(b, 160);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_t *c = ui_fut_label(r, "ПРОВЕРКА", &cyr_12, C_MUTED);
    lv_obj_set_width(c, 88);
    lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_CENTER, 0);
    return r;
}

static void equipment_fill(screen_ctx_t *c, lv_obj_t *body, bool embedded)
{
    (void)embedded;
    c->eq_mask = eq_mask_load(c->mode);

    eq_header_row(body);

    lv_obj_t *list = scroll_panel(body);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_pad_gap(list, 4, 0);

    for (int i = 0; i < EQ_N; i++) {
        if (i == 9) continue; /* резерв скрыт, если не сконфигурирован */
        if (c->id == UI_GEN_DIAG_TEST_ACTUATORS && !can_hmi_test_supported(i)) continue;
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, EQ_ROW_H);
        lv_obj_set_style_radius(row, UI_CARD_R, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(UI_HMI_TILE_BG), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(UI_HMI_BORDER), 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_pad_all(row, 4, 0);
        lv_obj_set_style_pad_gap(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *cb = lv_checkbox_create(row);
        lv_checkbox_set_text(cb, "");
        lv_obj_set_size(cb, 40, 40);
        if (c->eq_mask & (1u << i)) lv_obj_add_state(cb, LV_STATE_CHECKED);
        c->eq_cb[i] = cb;
        if (c->id == UI_GEN_DIAG_TEST_ACTUATORS) lv_obj_add_flag(cb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(cb, on_eq_check, LV_EVENT_VALUE_CHANGED,
                            (void *)(intptr_t)i);

        lv_obj_t *name = ui_fut_label(row, EQ_CH[i].name, &cyr_14, C_WHITE);
        lv_obj_set_flex_grow(name, 1);
        lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);

        lv_obj_t *val = ui_fut_label(row, "—", &cyr_16, C_MUTED);
        lv_obj_set_width(val, 160);
        lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
        c->lbl[i] = val;

        if (EQ_CH[i].actuator && can_hmi_test_supported(i)) {
            lv_obj_t *btn = lv_btn_create(row);
            lv_obj_set_size(btn, 88, 40);
            lv_obj_set_style_radius(btn, UI_CARD_R, 0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(UI_NEON_BLUE), 0);
            lv_obj_add_event_cb(btn, on_eq_test, LV_EVENT_CLICKED,
                                (void *)(intptr_t)i);
            lv_obj_t *bl = ui_fut_label(btn, "Тест", &cyr_14, lv_color_hex(UI_HMI_BG_DEEP));
            lv_obj_center(bl);
            c->eq_tbtn[i] = btn;
        } else {
            lv_obj_t *sp = lv_obj_create(row);
            lv_obj_set_size(sp, 88, 40);
            lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(sp, 0, 0);
            lv_obj_clear_flag(sp, LV_OBJ_FLAG_SCROLLABLE);
        }
    }

    if (!embedded && c->id != UI_GEN_DIAG_TEST_ACTUATORS) {
        lv_obj_t *row = action_row(body, 44);
        s_eq_src_dd = lv_dropdown_create(row);
        lv_obj_set_width(s_eq_src_dd, 190);
        lv_obj_set_height(s_eq_src_dd, 44);
        lv_dropdown_set_options(s_eq_src_dd,
            "Дистилляция\nРектификация\nПивоварня\nПВК\nНБК\nВакуум\n"
            "Двойная\nБрожение");
        /* Без явного шрифта список рисуется montserrat без кириллицы.
         * Стрелке (символ LV_SYMBOL_DOWN) оставляем символьный montserrat. */
        lv_obj_set_style_text_font(s_eq_src_dd, &cyr_16, 0);
        /* Стрелка — символ LV_SYMBOL_DOWN, в cyr_16 его нет: убираем её. */
        lv_dropdown_set_symbol(s_eq_src_dd, NULL);
        lv_obj_set_style_bg_color(s_eq_src_dd,
                                  lv_color_hex(UI_HMI_PANEL_BG), 0);
        lv_obj_set_style_bg_opa(s_eq_src_dd, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_eq_src_dd,
                                      lv_color_hex(UI_HMI_BORDER), 0);
        lv_obj_set_style_border_width(s_eq_src_dd, 1, 0);
        lv_obj_set_style_text_color(s_eq_src_dd, lv_color_hex(0xFFFFFF), 0);
        lv_obj_t *dd_list = lv_dropdown_get_list(s_eq_src_dd);
        if (dd_list) lv_obj_set_style_text_font(dd_list, &cyr_16, 0);
        action_btn(row, "КОПИРОВАТЬ", on_eq_copy, NULL, UI_HMI_PANEL_BG);
        action_btn(row, "ПО УМОЛЧАНИЮ", on_eq_default, NULL, UI_NEON_BLUE);
    }

    c->status = ui_fut_label(body,
        c->id == UI_GEN_DIAG_TEST_ACTUATORS ?
        "Нужен сервисный режим · Клапаны только SSR · Проверка выхода до 3 с" :
        "Галочка = канал участвует в режиме · сохраняется сразу",
        &cyr_12, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_label_set_long_mode(c->status, LV_LABEL_LONG_DOT);

    eq_update_data(c);
}

static lv_obj_t *create_equipment(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    int mode = screen_mode(id);
    screen_ctx_t *c = ctx_create(id, mode_name(mode), &body);
    if (!c) return NULL;
    c->mode = mode;
    equipment_fill(c, body, false);
    c->timer = lv_timer_create(equipment_tick, 1000, c);
    return c->scr;
}

static void limits_apply(screen_ctx_t *c)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;

    /* 0..5 — уставки режима, читаются по одной за тик, чтобы не блокировать UI */
    static const int fields[6] = { 0, 2, 3, 4, 9, 10 };
    int i = c->aux % 6;
    c->aux = (c->aux + 1) % 6;
    float v = 0;
    if (hmi_can_read_mode_field(c->mode, fields[i], &v) == ESP_OK) {
        if (fields[i] == 10) {
            set_lbl(c->lbl[i], v >= 0.5f ? "ВКЛ" : "ВЫКЛ",
                    v >= 0.5f ? C_GREEN : C_MUTED);
        } else {
            int dec = (fields[i] == 0) ? 0 : 1;
            set_text_if_changed(c->lbl[i], "%.*f", dec, (double)v);
            lv_obj_set_style_text_color(c->lbl[i], C_WHITE, 0);
        }
    }

    set_lbl(c->lbl[6], tm->estop_active ? "НАЖАТ" : "OK",
            tm->estop_active ? C_RED : C_GREEN);
    set_lbl(c->lbl[7], tm->flood_active ? "АКТИВЕН" : "OK",
            tm->flood_active ? C_ORANGE : C_GREEN);
    set_lbl(c->lbl[8], tm->overflow_latched ? "ПЕРЕПОЛНЕНИЕ" : "OK",
            tm->overflow_latched ? C_RED : C_GREEN);
    set_lbl(c->lbl[9], tm->volume_guard_active ? "АКТИВЕН" : "OK",
            tm->volume_guard_active ? C_YELLOW : C_GREEN);
    set_lbl(c->lbl[10], tm->eq_lock_active ? "ЗАБЛОКИРОВАНО" : "OK",
            tm->eq_lock_active ? C_YELLOW : C_GREEN);
    lv_label_set_text_fmt(c->lbl[11], "%u%%", (unsigned)tm->lv);
}

static void limits_tick(lv_timer_t *t)
{
    limits_apply((screen_ctx_t *)t->user_data);
}

static void limits_fill(screen_ctx_t *c, lv_obj_t *body)
{

    lv_obj_t *cols = tile_row(body, 0);
    lv_obj_set_flex_grow(cols, 1);
    lv_obj_t *left = card(cols, "УСТАВКИ РЕЖИМА", 1);
    lv_obj_set_height(left, LV_PCT(100));
    static const char *ln[] = {
        "Мощность, %", "Т куба, °C", "Т колонны, °C", "dT, °C",
        "Конец отбора, °C", "Автопереход",
    };
    for (int i = 0; i < 6; i++)
        row_item(left, ln[i], "—", C_WHITE, &c->lbl[i]);

    lv_obj_t *right = card(cols, "ГАРДЫ И БЛОКИРОВКИ", 1);
    lv_obj_set_height(right, LV_PCT(100));
    static const char *rn[] = {
        "E-STOP", "Флуд", "Переполнение", "Объёмный гард",
        "EQ lock", "Текущий уровень",
    };
    for (int i = 0; i < 6; i++)
        row_item(right, rn[i], "—", C_GREEN, &c->lbl[6 + i]);

    c->status = ui_fut_label(body,
        "Уставки читаются через CAN; гарды — из телеметрии",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    limits_apply(c);
}

static lv_obj_t *create_limits(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, mode_name(screen_mode(id)), &body);
    if (!c) return NULL;
    limits_fill(c, body);
    c->timer = lv_timer_create(limits_tick, 500, c);
    return c->scr;
}

/* ======================= настройка режима: вкладки (B2) ======================= */

static lv_obj_t *s_tab_btn[5];

static void settings_tab_style(int active)
{
    for (int i = 0; i < 5; i++) {
        if (!s_tab_btn[i]) continue;
        bool on = (i == active);
        lv_obj_set_style_bg_color(s_tab_btn[i],
            lv_color_hex(on ? 0x17423F : UI_HMI_PANEL_BG), 0);
        lv_obj_set_style_border_color(s_tab_btn[i],
            lv_color_hex(on ? UI_NEON_BLUE : UI_HMI_BORDER), 0);
        lv_obj_set_style_border_width(s_tab_btn[i], on ? 2 : 1, 0);
        lv_obj_set_style_shadow_width(s_tab_btn[i], 0, 0);
        lv_obj_t *lbl = lv_obj_get_child(s_tab_btn[i], 0);
        if (lbl) lv_obj_set_style_text_color(lbl,
            lv_color_hex(on ? UI_NEON_BLUE : UI_MUTED_BLUE), 0);
    }
}

static void recipes_fill(screen_ctx_t *c, lv_obj_t *body){
    int l = ui_gen_find("recipe_load");
    int s = ui_gen_find("recipe_save");
    int o = ui_gen_find("recipe_io");
    lv_obj_t *a1 = action_row(body, 44);
    action_btn(a1, "ЗАГРУЗИТЬ", nav_cb, (void *)(intptr_t)l, UI_NEON_BLUE);
    action_btn(a1, "СОХРАНИТЬ", nav_cb, (void *)(intptr_t)s, UI_HMI_PANEL_BG);
    action_btn(a1, "ИМПОРТ / ЭКСПОРТ", nav_cb, (void *)(intptr_t)o,
               UI_HMI_PANEL_BG);
    lv_obj_t *cardp = card(body, "РЕЦЕПТЫ", 1);
    lv_obj_set_width(cardp, LV_PCT(100));
    lv_obj_t *hint = ui_fut_label(cardp,
        "Файлы: /sdcard/recipes/*.json\n"
        "Загрузка отправляет JSON на контроллер по CAN, сохранение пишет "
        "текущие параметры режима на SD.",
        &cyr_14, C_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    c->status = ui_fut_label(body, "Рецепты режима", &cyr_12, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
}

/* ---------- вкладка «ЭКРАН»: выбор пользовательской схемы для режима ---------- */

static char s_screen_choices[16][64];

static void settings_refresh_cb(lv_timer_t *t)
{
    (void)t;
    if (s_ctx && s_ctx->id == UI_GEN_SETTINGS) settings_show(s_ctx, 4);
}

static void on_screen_choice(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    int mode = v >> 8;
    int idx = v & 0xFF;
    const char *name = idx ? s_screen_choices[idx - 1] : "";
    ui_state_layout_store(mode, name);
    set_status("Экран режима: %s. Применится при следующем открытии.",
               idx ? name : "штатный дашборд");
    /* NVS пишется в очереди — перерисуем вкладку чуть позже, чтобы
     * подсветка «ВЫБРАН» обновилась. */
    lv_timer_t *rt = lv_timer_create(settings_refresh_cb, 600, NULL);
    if (rt) lv_timer_set_repeat_count(rt, 1);
}

static void screen_choice_row(lv_obj_t *list, const char *title, bool active,
                              int mode, int idx)
{
    lv_obj_t *b = lv_btn_create(list);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_height(b, 44);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(active ? UI_HMI_PANEL_BG
                                                     : UI_HMI_TILE_BG), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(active ? UI_NEON_BLUE
                                                         : UI_HMI_BORDER), 0);
    lv_obj_set_style_border_width(b, active ? 2 : 1, 0);
    lv_obj_add_event_cb(b, on_screen_choice, LV_EVENT_CLICKED,
                        (void *)(intptr_t)((mode << 8) | idx));
    lv_obj_t *l = ui_fut_label(b, title, &cyr_14, active ? C_CYAN : C_WHITE);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 8, 0);
    if (active) {
        lv_obj_t *m = ui_fut_label(b, "ВЫБРАН", &cyr_12, C_CYAN);
        lv_obj_align(m, LV_ALIGN_RIGHT_MID, -8, 0);
    }
}

static void screen_fill(screen_ctx_t *c, lv_obj_t *body)
{
    int mode = c->mode;
    char cur[40] = "";
    bool has = ui_custom_layout_name(mode, cur, sizeof(cur));

    lv_obj_t *hint = ui_fut_label(body,
        "Что открывать для этого режима. Схемы лежат на карте в layouts/ "
        "(конструктор: tools/hmi_designer). Если SD нет — всегда штатный дашборд.",
        &cyr_12, C_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);

    screen_choice_row(body, "Штатный дашборд", !has, mode, 0);

    int n = ui_custom_layout_list(s_screen_choices, 16);
    if (n == 0) {
        lv_obj_t *l = ui_fut_label(body, "На карте нет схем (layouts/)",
                                   &cyr_14, C_MUTED);
        lv_obj_set_width(l, LV_PCT(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    for (int i = 0; i < n; i++) {
        bool active = has && strcmp(cur, s_screen_choices[i]) == 0;
        screen_choice_row(body, s_screen_choices[i], active, mode, i + 1);
    }

    c->status = ui_fut_label(body, has ? "Выбрана своя схема" : "Штатный дашборд",
                             &cyr_12, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
}

static void settings_show(screen_ctx_t *c, int tab)
{
    if (!c || !c->content) return;
    if (s_eq_test_timer) eq_test_finish(true);
    if (c->timer) {
        lv_timer_del(c->timer);
        c->timer = NULL;
    }
    memset(c->eq_tbtn, 0, sizeof(c->eq_tbtn));
    for (int i = 0; i < 24; i++) c->lbl[i] = NULL;
    lv_obj_clean(c->content);
    c->tab = (uint8_t)tab;

    switch (tab) {
    case 0:
        params_fill(c, c->content, true);
        c->timer = lv_timer_create(params_tick, 250, c);
        break;
    case 1:
        recipes_fill(c, c->content);
        break;
    case 2:
        equipment_fill(c, c->content, true);
        c->timer = lv_timer_create(equipment_tick, 1000, c);
        break;
    case 3:
        limits_fill(c, c->content);
        c->timer = lv_timer_create(limits_tick, 500, c);
        break;
    case 4:
        screen_fill(c, c->content);
        break;
    default:
        limits_fill(c, c->content);
        c->timer = lv_timer_create(limits_tick, 500, c);
        break;
    }
    settings_tab_style(tab);
    if (tab == 0 || tab == 2 || tab == 3) {
        ui_gen_screen_t target = tab == 0 ? UI_GEN_PARAMS :
                                 tab == 2 ? UI_GEN_EQUIPMENT : UI_GEN_LIMITS;
        action_btn(action_row(c->content, 44), "Открыть на весь экран", nav_cb,
                   (void *)(intptr_t)target, UI_HMI_PANEL_BG);
    }
}

static void on_settings_tab(lv_event_t *e)
{
    int tab = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_ctx) settings_show(s_ctx, tab);
}

static lv_obj_t *create_settings(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, mode_name(screen_mode(id)), &body);
    if (!c) return NULL;

    lv_obj_t *bar = tile_row(body, 44);
    static const char *names[5] = {
        "Параметры", "Рецепты", "Оборудование", "Пределы", "Экран"
    };
    for (int i = 0; i < 5; i++) {
        lv_obj_t *b = lv_btn_create(bar);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, 44);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_radius(b, UI_CARD_R, 0);
        lv_obj_add_event_cb(b, on_settings_tab, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
        lv_obj_t *l = ui_fut_label(b, names[i], &cyr_16, C_WHITE);
        lv_obj_center(l);
        s_tab_btn[i] = b;
    }

    c->content = lv_obj_create(body);
    lv_obj_set_width(c->content, LV_PCT(100));
    lv_obj_set_flex_grow(c->content, 1);
    lv_obj_set_flex_flow(c->content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(c->content, 0, 0);
    lv_obj_set_style_pad_gap(c->content, 4, 0);
    lv_obj_set_style_bg_opa(c->content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c->content, 0, 0);
    /* Вкладки выше экрана — контент прокручивается, а не обрезается. */
    lv_obj_add_flag(c->content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(c->content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c->content, LV_SCROLLBAR_MODE_AUTO);

    settings_show(c, 0);
    return c->scr;
}


/* ======================= файловые списки ======================= */

static void files_rebuild(screen_ctx_t *c)
{
    if (!c || !c->list) return;
    lv_obj_clean(c->list);
    c->nfiles = scan_files(c->dir, c->ext, c->files, UI_GEN_MAX_FILES);
    if (c->nfiles == 0) {
        lv_obj_t *l = ui_fut_label(c->list,
            hmi_storage_sd_ready() ? "Файлов нет" : "SD-карта не найдена",
            &cyr_16, C_ORANGE);
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        if (hmi_storage_sd_ready())
            lv_label_set_text_fmt(l, "В каталоге %s нет файлов %s",
                                  c->dir, c->ext);
        return;
    }
    for (int i = 0; i < c->nfiles; i++) {
        list_row(c->list, c->files[i], NULL, c->file_cb,
                 (void *)(intptr_t)i);
    }
}

/* Склейка каталога и имени файла с гарантированной обрезкой по размеру
 * буфера (без предупреждений format-truncation). */
static void path_join(char *dst, size_t cap, const char *dir, const char *name)
{
    size_t used = 0;
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (dir) {
        size_t dl = strlen(dir);
        if (dl > cap - 1) dl = cap - 1;
        memcpy(dst, dir, dl);
        used = dl;
        dst[used] = '\0';
    }
    if (used + 2 <= cap) {
        dst[used++] = '/';
        dst[used] = '\0';
        if (name) {
            size_t nl = strlen(name);
            if (nl > cap - used - 1) nl = cap - used - 1;
            memcpy(dst + used, name, nl);
            used += nl;
            dst[used] = '\0';
        }
    }
}

static void set_sel_from_index(screen_ctx_t *c, int i)
{
    if (!c || i < 0 || i >= c->nfiles) return;
    path_join(c->sel, sizeof(c->sel), c->dir, c->files[i]);
}

static void on_files_refresh(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    files_rebuild(s_ctx);
    set_status("Список обновлён: %s", s_ctx->dir);
}

static lv_obj_t *files_screen(ui_gen_screen_t id, const char *dir,
                              const char *ext, const char *stage,
                              lv_event_cb_t on_click)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, stage, &body);
    if (!c) return NULL;
    snprintf(c->dir, sizeof(c->dir), "%s", dir);
    snprintf(c->ext, sizeof(c->ext), "%s", ext ? ext : "");
    c->file_cb = on_click;

    c->list = scroll_panel(body);
    files_rebuild(c);

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    set_status("%s · %s", dir, hmi_storage_sd_ready() ? "SD готова" : "SD нет");
    return c->scr;
}

/* ======================= рецепты ======================= */

static void recipe_note_selected(screen_ctx_t *c)
{
    if (!c) return;
    ui_state_job_t j = {
        .kind = UI_ST_RECIPE,
        .mode = (int8_t)c->mode,
    };
    snprintf(j.recipe, sizeof(j.recipe), "%s", c->sel);
    ui_state_post(&j);
}

static void on_recipe_send(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    recipe_note_selected(s_ctx);
    esp_err_t err = hmi_can_send_recipe(s_ctx->sel, 1, 8000);
    set_status(err == ESP_OK ? "Рецепт отправлен: %s"
                             : "Ошибка отправки %s (%s)",
               s_ctx->files[i], esp_err_to_name(err));
}

static void on_recipe_send_json(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    recipe_note_selected(s_ctx);
    esp_err_t err = hmi_can_send_recipe(s_ctx->sel, 0, 8000);
    set_status(err == ESP_OK ? "JSON отправлен: %s"
                             : "Ошибка отправки %s (%s)",
               s_ctx->files[i], esp_err_to_name(err));
}

static void save_current_recipe(screen_ctx_t *c, const char *dir)
{
    if (!c) return;
    cJSON *root = cJSON_CreateObject();
    if (!root) { set_status("Нет памяти для рецепта"); return; }
    cJSON_AddStringToObject(root, "mode", mode_can_key(c->mode));
    cJSON_AddNumberToObject(root, "mode_id", c->mode);
    static const char *keys[11] = {
        "power_pct", "take_rate_ml_min", "cube_temp", "column_temp",
        "delta_temp", "stabilize_s", "heads_min", "heads_ml", "hearts_ml",
        "end_threshold", "auto_switch"
    };
    for (int i = 0; i < 11; i++)
        cJSON_AddNumberToObject(root, keys[i], (double)c->pf_val[i]);
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!txt) { set_status("Не удалось сформировать JSON"); return; }

    char path[UI_GEN_PATH_LEN];
    snprintf(path, sizeof(path), "%s/%s_%lu.json", dir,
             mode_can_key(c->mode),
             (unsigned long)(esp_timer_get_time() / 1000000ULL));
    bool ok = hmi_storage_write_file(path, txt, strlen(txt));
    cJSON_free(txt);
    set_status(ok ? "Сохранено: %s" : "Не удалось записать %s", path);
}

static void recipe_read_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    int i = c->aux;
    c->aux = (c->aux + 1) % 11;
    float v = 0;
    if (hmi_can_read_mode_field(c->mode, i, &v) == ESP_OK) c->pf_val[i] = v;
    if (i == 10)
        set_status("Параметры прочитаны с контроллера");
    else if (!hmi_telemetry_get()->link && i == 0)
        set_status("Нет связи CAN: значения остаются прежними");
}

static void on_recipe_save_btn(lv_event_t *e)
{
    (void)e;
    save_current_recipe(s_ctx, HMI_SD_MOUNT_POINT "/recipes");
}

static lv_obj_t *create_recipe_save(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, mode_name(screen_mode(id)),
                                 &body);
    if (!c) return NULL;
    c->mode = screen_mode(id);

    lv_obj_t *cardp = card(body, "ТЕКУЩИЕ ПАРАМЕТРЫ", 1);
    lv_obj_set_width(cardp, LV_PCT(100));
    for (int i = 0; i < 11; i++) {
        row_item(cardp, param_name(c->mode, i), "—", C_WHITE, &c->lbl[i]);
        set_text_if_changed(c->lbl[i], "—");
    }

    c->status = ui_fut_label(body,
        "Рецепт сохраняется в /sdcard/recipes", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СОХРАНИТЬ В SD", on_recipe_save_btn, NULL, 0x1D6B3A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->timer = lv_timer_create(recipe_read_tick, 250, c);
    return c->scr;
}

static lv_obj_t *create_recipe_load(ui_gen_screen_t id)
{
    lv_obj_t *scr = files_screen(id, HMI_SD_MOUNT_POINT "/recipes", ".json",
                                 "РЕЦЕПТЫ", on_recipe_send);
    if (s_ctx) set_status("Нажмите файл, чтобы отправить его на контроллер");
    return scr;
}

/* ---------- импорт/экспорт рецептов ---------- */

static int verify_recipe_files(char *out, size_t cap)
{
    char names[UI_GEN_MAX_FILES][64];
    int n = hmi_storage_list_dir(HMI_SD_MOUNT_POINT "/recipes", names,
                                 UI_GEN_MAX_FILES);
    int ok = 0, bad = 0;
    char *buf = (char *)malloc(4097);
    if (!buf) { snprintf(out, cap, "Нет памяти для проверки"); return -1; }
    for (int i = 0; i < n; i++) {
        size_t len = strlen(names[i]);
        if (len < 5 || strcmp(names[i] + len - 5, ".json") != 0) continue;
        char path[UI_GEN_PATH_LEN];
        path_join(path, sizeof(path), HMI_SD_MOUNT_POINT "/recipes", names[i]);
        size_t r = hmi_storage_read_file(path, buf, 4096);
        buf[r] = '\0';
        cJSON *doc = r ? cJSON_Parse(buf) : NULL;
        if (doc) { ok++; cJSON_Delete(doc); }
        else bad++;
    }
    free(buf);
    snprintf(out, cap, "Проверено %d: OK %d, ошибок %d", ok + bad, ok, bad);
    char line[160];
    snprintf(line, sizeof(line), "%lu,%d,%d,%d", 
             (unsigned long)(esp_timer_get_time() / 1000000ULL), ok + bad, ok, bad);
    hmi_storage_append_line(HMI_SD_MOUNT_POINT "/logs/verify.csv", line);
    return ok + bad;
}

static void on_recipe_verify(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    char msg[96];
    int n = verify_recipe_files(msg, sizeof(msg));
    if (n < 0) { set_status("%s", msg); return; }
    set_status("%s · /sdcard/logs/verify.csv", msg);
}

static void on_recipe_export(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    cJSON *root = cJSON_CreateObject();
    if (!root || !tm) { if (root) cJSON_Delete(root); return; }
    cJSON_AddStringToObject(root, "mode", mode_can_key(s_ctx->mode));
    cJSON_AddNumberToObject(root, "mode_id", s_ctx->mode);
    cJSON_AddNumberToObject(root, "cube_temp", (double)tm->tc);
    cJSON_AddNumberToObject(root, "set_temp", (double)tm->ts);
    cJSON_AddNumberToObject(root, "power", (double)tm->p);
    cJSON_AddNumberToObject(root, "flow", (double)tm->flow);
    cJSON_AddNumberToObject(root, "elapsed_s", (double)tm->elapsed);
    for (int i = 0; i < 11; i++) {
        char key[24];
        snprintf(key, sizeof(key), "field_%d", i);
        cJSON_AddNumberToObject(root, key, (double)s_ctx->pf_val[i]);
    }
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    bool ok = txt && hmi_storage_write_file(
        HMI_SD_MOUNT_POINT "/logs/recipe_export.json", txt, strlen(txt));
    if (txt) cJSON_free(txt);
    set_status(ok ? "Экспорт: /sdcard/logs/recipe_export.json"
                  : "Не удалось записать экспорт");
}

static lv_obj_t *create_recipe_io(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ИМПОРТ / ЭКСПОРТ", &body);
    if (!c) return NULL;
    snprintf(c->dir, sizeof(c->dir), "%s", HMI_SD_MOUNT_POINT "/recipes");
    snprintf(c->ext, sizeof(c->ext), "%s", ".json");
    c->file_cb = on_recipe_send_json;

    c->list = scroll_panel(body);
    files_rebuild(c);

    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПРОВЕРИТЬ", on_recipe_verify, NULL, 0x2A6E3B);
    action_btn(acts, "ЭКСПОРТ", on_recipe_export, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    char msg[96];
    verify_recipe_files(msg, sizeof(msg));
    c->lbl[0] = c->status;
    set_status("%s · нажмите файл для отправки JSON", msg);
    return c->scr;
}

/* ======================= подготовка ======================= */

static void on_import_copy(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    char *buf = (char *)malloc(9000);
    if (!buf) { set_status("Нет памяти для импорта"); return; }
    size_t n = hmi_storage_read_file(s_ctx->sel, buf, 8999);
    char dst[UI_GEN_PATH_LEN];
    path_join(dst, sizeof(dst), HMI_SD_MOUNT_POINT "/recipes",
              s_ctx->files[i]);
    bool ok = n > 0 && hmi_storage_write_file(dst, buf, n);
    free(buf);
    set_status(ok ? "Импортировано: %s" : "Не удалось импортировать %s",
               s_ctx->files[i]);
}

static void on_import_verify(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    char msg[96];
    int n = verify_recipe_files(msg, sizeof(msg));
    if (n >= 0) lv_label_set_text(s_ctx->lbl[0], msg);
    set_status("%s", msg);
}

static lv_obj_t *create_prep_import_file(ui_gen_screen_t id)
{
    lv_obj_t *scr = files_screen(id, HMI_SD_MOUNT_POINT "/import", "",
                                 "ИМПОРТ", on_import_copy);
    if (s_ctx) {
        s_ctx->lbl[0] = s_ctx->status;
        set_status("Нажмите файл, чтобы скопировать в /sdcard/recipes");
    }
    return scr;
}

static void version_get(char *out, size_t cap)
{
    uint8_t a = 0, b = 0, c = 0;
    esp_err_t err = hmi_can_read_controller_version(&a, &b, &c);
    if (err == ESP_OK)
        snprintf(out, cap, "Контроллер: %u.%u.%u", (unsigned)a,
                 (unsigned)b, (unsigned)c);
    else
        snprintf(out, cap, "Контроллер: нет ответа (%s)", esp_err_to_name(err));
}

static void prep_scan_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    uint32_t rx = 0, frames = 0;
    uint16_t lat = 0;
    bool link = false;
    hmi_can_get_stats(&rx, &frames, &lat, &link);
    lv_label_set_text_fmt(c->lbl[0], "%s", link ? "ОБМЕН" : "НЕТ СВЯЗИ");
    lv_obj_set_style_text_color(c->lbl[0], link ? C_GREEN : C_ORANGE, 0);
    lv_label_set_text_fmt(c->lbl[1], "%lu", (unsigned long)frames);
    lv_label_set_text_fmt(c->lbl[2], "%lu", (unsigned long)rx);
    lv_label_set_text_fmt(c->lbl[3], "%u мс", (unsigned)lat);
    char ver[64];
    version_get(ver, sizeof(ver));
    lv_label_set_text(c->lbl[4], ver);
    lv_label_set_text_fmt(c->lbl[5], "%u", (unsigned)hmi_storage_sd_ready());
}

static lv_obj_t *create_prep_eq_scan(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ОБОРУДОВАНИЕ", &body);
    if (!c) return NULL;
    lv_obj_t *cardp = card(body, "СКАНИРОВАНИЕ ШИНЫ И МОДУЛЕЙ", 1);
    lv_obj_set_width(cardp, LV_PCT(100));
    static const char *names[] = {
        "Связь CAN", "Кадров принято", "Ошибок RX", "Задержка",
        "Версия контроллера", "SD-карта HMI",
    };
    for (int i = 0; i < 6; i++)
        row_item(cardp, names[i], "—", C_WHITE, &c->lbl[i]);

    c->status = ui_fut_label(body, "Опрос выполняется каждые 2 с",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    prep_scan_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(prep_scan_tick, 2000, c);
    return c->scr;
}

/* on_files_refresh выше использует c->list; для экрана сканирования
 * достаточно перезапустить таймер вручную. */

static void on_prep_export(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!tm) return;
    char line[256];
    snprintf(line, sizeof(line),
             "%lu,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%lu,%lu,%lu,%d,%d,%d,%d,%d",
             (unsigned long)(esp_timer_get_time() / 1000000ULL),
             (int)tm->link, (int)hmi_storage_sd_ready(),
             (double)tm->tc, (double)tm->ts, (double)tm->p, (double)tm->flow,
             (double)tm->baro, (unsigned long)tm->frames,
             (unsigned long)tm->rx_err, (unsigned long)(tm->heap / 1024u),
             (int)tm->estop_active, (int)tm->flood_active,
             (int)tm->scale_ready, (int)tm->overflow_latched,
             (int)tm->zmpt_fault);
    bool ok = hmi_storage_append_line(HMI_SD_MOUNT_POINT "/logs/prep_export.csv",
                                      line);
    set_status(ok ? "Экспорт: /sdcard/logs/prep_export.csv"
                  : "Не удалось записать экспорт");
}

static lv_obj_t *create_prep_import_can(ui_gen_screen_t id)
{
    return files_screen(id, HMI_SD_MOUNT_POINT "/recipes", ".json",
                        "ИМПОРТ ПО CAN", on_recipe_send_json);
}

static lv_obj_t *create_prep_import_verify(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРОВЕРКА ФАЙЛОВ", &body);
    if (!c) return NULL;
    char msg[96];
    verify_recipe_files(msg, sizeof(msg));
    lv_obj_t *p = card(body, "РЕЗУЛЬТАТ ПРОВЕРКИ JSON", 1);
    lv_obj_set_width(p, LV_PCT(100));
    c->lbl[0] = ui_fut_label(p, msg, &cyr_20, C_WHITE);
    lv_obj_set_width(c->lbl[0], LV_PCT(100));
    lv_label_set_long_mode(c->lbl[0], LV_LABEL_LONG_WRAP);

    c->status = ui_fut_label(body, "Файлы: /sdcard/recipes/*.json",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПОВТОРИТЬ", on_import_verify, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_prep_export(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЭКСПОРТ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СОСТОЯНИЕ ДЛЯ ЭКСПОРТА", 1);
    lv_obj_set_width(p, LV_PCT(100));
    c->lbl[0] = ui_fut_label(p, "Нажмите ЭКСПОРТ, чтобы записать CSV",
                             &cyr_18, C_WHITE);
    lv_obj_set_width(c->lbl[0], LV_PCT(100));
    lv_label_set_long_mode(c->lbl[0], LV_LABEL_LONG_WRAP);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЭКСПОРТ", on_prep_export, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_prep_eq_map(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "КАРТА КАНАЛОВ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ФАКТИЧЕСКИЕ КАНАЛЫ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[] = {
        "Т куба · ADC", "Уставка · контроллер", "Мощность · PWM",
        "Уровень · поплавок", "Поток · счётчик", "Давление · PT506",
        "Весы · HX711", "ZMPT · 3 канала",
    };
    for (int i = 0; i < 8; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);

    c->status = ui_fut_label(body, "Источник: телеметрия CAN", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЭКСПОРТ", on_prep_export, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->timer = lv_timer_create((lv_timer_cb_t)NULL, 1000, c);
    if (c->timer) { lv_timer_del(c->timer); c->timer = NULL; }
    return c->scr;
}

static lv_obj_t *create_prep_eq_versions(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ВЕРСИИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ВЕРСИИ ПО", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "HMI", esp_app_get_description()->version, C_WHITE, &c->lbl[0]);
    row_item(p, "Контроллер", "—", C_WHITE, &c->lbl[1]);
    row_item(p, "ESP-IDF", esp_get_idf_version(), C_WHITE, &c->lbl[2]);
    row_item(p, "Дата сборки", esp_app_get_description()->date, C_WHITE,
             &c->lbl[3]);
    char ver[64];
    version_get(ver, sizeof(ver));
    lv_label_set_text(c->lbl[1], ver + (strncmp(ver, "Контроллер: ", 12) == 0 ? 12 : 0));
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- профили ---------- */

enum { PROF_SLOTS = 8 };

static void prof_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    int active = -1;
    hmi_can_profile_active(&active);
    for (int i = 0; i < PROF_SLOTS; i++) {
        char name[40] = {0};
        if (hmi_can_profile_name(i, name, sizeof(name)) != ESP_OK || !name[0])
            snprintf(name, sizeof(name), "Слот %d · пусто", i + 1);
        lv_label_set_text(c->lbl[i], name);
        lv_obj_set_style_text_color(c->lbl[i],
            i == active ? C_GREEN : C_WHITE, 0);
    }
}

static void on_prof_load(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    esp_err_t err = hmi_can_profile_load(slot);
    set_status(err == ESP_OK ? "Загружен профиль %d" : "Ошибка загрузки (%s)",
               slot + 1, esp_err_to_name(err));
    if (s_ctx) prof_tick(&(lv_timer_t){ .user_data = s_ctx });
}

static void on_prof_save(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    char name[40];
    snprintf(name, sizeof(name), "Профиль %d", slot + 1);
    esp_err_t err = hmi_can_profile_save(slot, name);
    set_status(err == ESP_OK ? "Сохранён профиль %d" : "Ошибка сохранения (%s)",
               slot + 1, esp_err_to_name(err));
    if (s_ctx) prof_tick(&(lv_timer_t){ .user_data = s_ctx });
}

static void on_prof_delete(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    esp_err_t err = hmi_can_profile_save(slot, "");
    set_status(err == ESP_OK ? "Слот %d очищен" : "Ошибка очистки (%s)",
               slot + 1, esp_err_to_name(err));
    if (s_ctx) prof_tick(&(lv_timer_t){ .user_data = s_ctx });
}

static void on_prof_copy(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    char name[40] = {0};
    if (hmi_can_profile_name(slot, name, sizeof(name)) != ESP_OK || !name[0])
        snprintf(name, sizeof(name), "Профиль %d", slot + 1);
    int dst = (slot + 1) % PROF_SLOTS;
    esp_err_t err = hmi_can_profile_save(dst, name);
    set_status(err == ESP_OK ? "%s → слот %d" : "Ошибка копирования (%s)",
               name, dst + 1, esp_err_to_name(err));
    if (s_ctx) prof_tick(&(lv_timer_t){ .user_data = s_ctx });
}

static lv_obj_t *create_prep_profiles(ui_gen_screen_t id, int action)
{
    static const char *stages[] = { "СПИСОК", "НОВЫЙ", "КОПИЯ", "УДАЛЕНИЕ" };
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, stages[action & 3], &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СЛОТЫ ПРОФИЛЕЙ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    lv_event_cb_t cb = action == 0 ? on_prof_load :
                       action == 1 ? on_prof_save :
                       action == 2 ? on_prof_copy : on_prof_delete;
    for (int i = 0; i < PROF_SLOTS; i++) {
        lv_obj_t *row = ui_fut_panel(p);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 30);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(row, 4, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *n = ui_fut_label(row, "—", &cyr_14, C_MUTED);
        lv_obj_set_flex_grow(n, 1);
        c->lbl[i] = n;
        ui_fut_label(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, C_CYAN);
    }
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    prof_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(prof_tick, 3000, c);
    return c->scr;
}

/* ---------- калибровки и проверки ---------- */

static void send_power(int pct)
{
    char json[48];
    snprintf(json, sizeof(json), "{\"cmd\":\"power\",\"value\":%d}", pct);
    esp_err_t err = hmi_can_enqueue_cmd(json);
    set_status(err == ESP_OK ? "Мощность %d%% отправлена" : "CAN занят (%s)",
               pct, esp_err_to_name(err));
}

static void on_power0(lv_event_t *e)   { (void)e; send_power(0); }
static void on_power50(lv_event_t *e)  { (void)e; send_power(50); }
static void on_power100(lv_event_t *e) { (void)e; send_power(100); }

static void meas_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;
    switch (c->aux) {
    case 0: /* температура */
        set_text_if_changed(c->lbl[0], "%.2f °C", (double)tm->tc);
        set_text_if_changed(c->lbl[1], "%.2f °C", (double)tm->ts);
        set_text_if_changed(c->lbl[2], "%.2f °C", (double)(tm->ts - tm->tc));
        set_text_if_changed(c->lbl[3], "%.0f %%", (double)tm->p);
        break;
    case 1: /* уровень */
        set_text_if_changed(c->lbl[0], "%u %%", (unsigned)tm->lv);
        set_lbl(c->lbl[1], tm->volume_overflow ? "ПЕРЕПОЛНЕНИЕ" : "OK",
                tm->volume_overflow ? C_RED : C_GREEN);
        set_lbl(c->lbl[2], tm->volume_no_flow ? "НЕТ ПОТОКА" : "OK",
                tm->volume_no_flow ? C_YELLOW : C_GREEN);
        set_lbl(c->lbl[3], tm->volume_guard_active ? "АКТИВЕН" : "OK",
                tm->volume_guard_active ? C_YELLOW : C_GREEN);
        break;
    case 2: /* приводы */
        set_text_if_changed(c->lbl[0], "%.0f %%", (double)tm->p);
        set_lbl(c->lbl[1], tm->r ? "ВКЛ" : "ВЫКЛ", tm->r ? C_GREEN : C_MUTED);
        set_lbl(c->lbl[2], tm->flood_active ? "БЛОК" : "OK",
                tm->flood_active ? C_ORANGE : C_GREEN);
        set_lbl(c->lbl[3], tm->eq_lock_active ? "БЛОК" : "OK",
                tm->eq_lock_active ? C_YELLOW : C_GREEN);
        break;
    case 3: /* чек-лист */
        set_lbl(c->lbl[0], tm->link ? "ОК" : "НЕТ", tm->link ? C_GREEN : C_ORANGE);
        set_lbl(c->lbl[1], hmi_storage_sd_ready() ? "ОК" : "НЕТ",
                hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
        set_lbl(c->lbl[2], tm->estop_active ? "НАЖАТ" : "ОК",
                tm->estop_active ? C_RED : C_GREEN);
        set_lbl(c->lbl[3], tm->flood_active ? "АКТИВЕН" : "ОК",
                tm->flood_active ? C_ORANGE : C_GREEN);
        set_lbl(c->lbl[4], tm->scale_ready ? "ОК" : "НЕТ",
                tm->scale_ready ? C_GREEN : C_ORANGE);
        set_lbl(c->lbl[5], tm->zmpt_fault ? "ОШИБКА" : "ОК",
                tm->zmpt_fault ? C_ORANGE : C_GREEN);
        break;
    case 4: /* клапаны */
        set_lbl(c->lbl[0], tm->flood_active ? "АКТИВЕН" : "OK",
                tm->flood_active ? C_ORANGE : C_GREEN);
        set_lbl(c->lbl[1], tm->overflow_latched ? "ЗАЩЁЛКА" : "OK",
                tm->overflow_latched ? C_RED : C_GREEN);
        set_lbl(c->lbl[2], tm->volume_no_flow ? "НЕТ ПОТОКА" : "OK",
                tm->volume_no_flow ? C_YELLOW : C_GREEN);
        set_lbl(c->lbl[3], tm->volume_guard_active ? "АКТИВЕН" : "OK",
                tm->volume_guard_active ? C_YELLOW : C_GREEN);
        break;
    case 5: /* герметичность */
        set_text_if_changed(c->lbl[0], "%.2f бар", (double)tm->baro);
        set_text_if_changed(c->lbl[1], "%.2f бар", (double)tm->pt506_bar);
        set_text_if_changed(c->lbl[2], "%.1f кПа", (double)tm->xgzp_kpa);
        set_lbl(c->lbl[3], tm->zmpt_fault ? "ОШИБКА" : "OK",
                tm->zmpt_fault ? C_ORANGE : C_GREEN);
        break;
    case 6: /* нагрев */
        set_text_if_changed(c->lbl[0], "%.2f °C", (double)tm->tc);
        set_text_if_changed(c->lbl[1], "%.2f °C", (double)tm->ts);
        set_text_if_changed(c->lbl[2], "%.0f %%", (double)tm->p);
        set_lbl(c->lbl[3], tm->r ? "ВКЛ" : "ВЫКЛ", tm->r ? C_GREEN : C_MUTED);
        break;
    case 7: /* ручное управление, диагностика */
        set_text_if_changed(c->lbl[0], "%.0f %%", (double)tm->p);
        set_lbl(c->lbl[1], tm->r ? "ВКЛ" : "ВЫКЛ", tm->r ? C_GREEN : C_MUTED);
        set_lbl(c->lbl[2], tm->flood_active ? "БЛОК" : "OK",
                tm->flood_active ? C_ORANGE : C_GREEN);
        set_lbl(c->lbl[3], tm->eq_lock_active ? "БЛОК" : "OK",
                tm->eq_lock_active ? C_YELLOW : C_GREEN);
        set_text_if_changed(c->lbl[4], "%u %%", (unsigned)tm->lv);
        set_text_if_changed(c->lbl[5], "%.1f °C", (double)tm->tc);
        break;
    default:
        break;
    }
}

static void on_meas_record(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!s_ctx || !tm) return;
    char path[128];
    snprintf(path, sizeof(path), HMI_SD_MOUNT_POINT "/logs/cal_%s.csv",
             s_ctx->conf[0] ? s_ctx->conf : "points");
    char line[192];
    snprintf(line, sizeof(line),
             "%lu,%.3f,%.3f,%.2f,%.2f,%.3f,%.3f,%u,%d,%d,%d,%d",
             (unsigned long)(esp_timer_get_time() / 1000000ULL),
             (double)tm->tc, (double)tm->ts, (double)tm->p, (double)tm->flow,
             (double)tm->baro, (double)tm->scale_ml, (unsigned)tm->lv,
             (int)tm->estop_active, (int)tm->flood_active,
             (int)tm->scale_ready, (int)tm->zmpt_fault);
    bool ok = hmi_storage_append_line(path, line);
    set_status(ok ? "Точка записана: %s" : "Не удалось записать %s", path);
}

static lv_obj_t *create_prep_measure(ui_gen_screen_t id, const char *stage,
                                     const char *file, const char *const *names,
                                     int count, bool with_power, int kind)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, stage, &body);
    if (!c) return NULL;
    c->aux = kind;
    snprintf(c->conf, sizeof(c->conf), "%s", file);
    lv_obj_t *p = card(body, "ФАКТИЧЕСКИЕ ЗНАЧЕНИЯ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    for (int i = 0; i < count; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЗАПИСАТЬ ТОЧКУ", on_meas_record, NULL, 0x2A6E3B);
    if (with_power) {
        lv_obj_t *acts2 = action_row(body, 44);
        action_btn(acts2, "0%", on_power0, NULL, 0x2A3B4C);
        action_btn(acts2, "50%", on_power50, NULL, 0x8A6B16);
        action_btn(acts2, "100%", on_power100, NULL, 0x8C2A2A);
    }
    lv_obj_t *acts3 = action_row(body, 44);
    action_btn(acts3, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    meas_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(meas_tick, 1000, c);
    return c->scr;
}

/* ======================= диагностика ======================= */

static void diag_live_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;
    uint32_t rx = 0, frames = 0;
    uint16_t lat = 0;
    bool link = false;
    hmi_can_get_stats(&rx, &frames, &lat, &link);

    set_lbl(c->lbl[0], link ? "ОБМЕН" : "НЕТ СВЯЗИ",
            link ? C_GREEN : C_ORANGE);
    lv_label_set_text_fmt(c->lbl[1], "%lu", (unsigned long)frames);
    lv_label_set_text_fmt(c->lbl[2], "%lu", (unsigned long)rx);
    lv_label_set_text_fmt(c->lbl[3], "%u мс", (unsigned)lat);
    lv_label_set_text_fmt(c->lbl[4], "%.1f °C", (double)tm->tc);
    lv_label_set_text_fmt(c->lbl[5], "%.1f °C", (double)tm->ts);
    lv_label_set_text_fmt(c->lbl[6], "%.0f %%", (double)tm->p);
    lv_label_set_text_fmt(c->lbl[7], "%.2f л/мин", (double)tm->flow);
    lv_label_set_text_fmt(c->lbl[8], "%lu КБ", (unsigned long)(tm->heap / 1024u));
    set_lbl(c->lbl[9], hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
            hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
}

static lv_obj_t *create_diag_live(ui_gen_screen_t id, const char *stage,
                                  const char *const *names, int count)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, stage, &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ФАКТИЧЕСКИЕ ЗНАЧЕНИЯ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    for (int i = 0; i < count && i < 10; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "Источник: CAN-телеметрия и ESP-IDF",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    diag_live_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(diag_live_tick, 1000, c);
    return c->scr;
}

static lv_obj_t *create_diag_equipment(ui_gen_screen_t id)
{
    static const char *names[10] = {
        "Связь CAN", "Кадров", "Ошибок RX", "Задержка", "Т куба",
        "Уставка", "Мощность", "Поток", "Heap", "SD-карта",
    };
    return create_diag_live(id, "ОБОРУДОВАНИЕ", names, 10);
}

static lv_obj_t *create_diag_act_state(ui_gen_screen_t id)
{
    static const char *names[10] = {
        "Связь CAN", "Кадров", "Ошибок RX", "Задержка", "Т куба",
        "Уставка", "Мощность", "Поток", "Heap", "SD-карта",
    };
    return create_diag_live(id, "СОСТОЯНИЕ", names, 10);
}

static void sensors_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;
    struct { float v; float lo; float hi; const char *unit; } items[8] = {
        { tm->tc, -20, 120, "°C" }, { tm->ts, -20, 120, "°C" },
        { tm->p, 0, 100, "%" }, { (float)tm->lv, 0, 100, "%" },
        { tm->flow, 0, 100, "л/мин" }, { tm->baro, 0, 10, "бар" },
        { tm->scale_g, 0, 100000, "г" }, { (float)tm->zmpt_v1, 0, 300, "В" },
    };
    for (int i = 0; i < 8; i++) {
        bool ok = isfinite(items[i].v) && items[i].v >= items[i].lo &&
                  items[i].v <= items[i].hi;
        set_text_if_changed(c->lbl[i], "%.2f %s · %s",
                              (double)items[i].v, items[i].unit,
                              ok ? "OK" : "ВНЕ ДИАПАЗОНА");
        lv_obj_set_style_text_color(c->lbl[i], ok ? C_GREEN : C_ORANGE, 0);
    }
}

static lv_obj_t *create_diag_sensors(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ДАТЧИКИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ПРОВЕРКА ДИАПАЗОНОВ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[8] = {
        "Т куба", "Уставка", "Мощность", "Уровень", "Поток", "Давление",
        "Весы", "ZMPT V1",
    };
    for (int i = 0; i < 8; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body,
        "OK — значение в допуске; иначе проверьте датчик и CAN",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    sensors_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(sensors_tick, 1000, c);
    return c->scr;
}

static void on_test_record(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!tm) return;
    char line[192];
    snprintf(line, sizeof(line),
             "%lu,tc=%.2f,ts=%.2f,p=%.1f,flow=%.2f,baro=%.2f,lv=%u,"
             "link=%d,estop=%d,flood=%d,scale=%d,zmpt=%d",
             (unsigned long)(esp_timer_get_time() / 1000000ULL),
             (double)tm->tc, (double)tm->ts, (double)tm->p, (double)tm->flow,
             (double)tm->baro, (unsigned)tm->lv, (int)tm->link,
             (int)tm->estop_active, (int)tm->flood_active,
             (int)tm->scale_ready, (int)tm->zmpt_fault);
    bool ok = hmi_storage_append_line(HMI_SD_MOUNT_POINT "/logs/tests.csv", line);
    set_status(ok ? "Тест записан: /sdcard/logs/tests.csv"
                  : "Не удалось записать тест");
}

static void on_test_refresh(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    char *buf = (char *)malloc(6000);
    if (!buf) return;
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/logs/tests.csv",
                                     buf, 5999);
    buf[n] = '\0';
    const char *tail = n > 3500 ? buf + (n - 3500) : buf;
    lv_label_set_text(s_ctx->lbl[0], n ? tail : "Файл тестов ещё пуст");
    free(buf);
    set_status("Прочитано %u байт", (unsigned)n);
}

static lv_obj_t *create_diag_test_result(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "РЕЗУЛЬТАТ", &body);
    if (!c) return NULL;
    lv_obj_t *sp = scroll_panel(body);
    lv_obj_t *txt = ui_fut_label(sp, "Чтение /sdcard/logs/tests.csv",
                                 &cyr_14, C_WHITE);
    lv_obj_set_width(txt, LV_PCT(100));
    lv_label_set_long_mode(txt, LV_LABEL_LONG_WRAP);
    c->lbl[0] = txt;
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЗАПИСАТЬ ТЕСТ", on_test_record, NULL, 0x2A6E3B);
    action_btn(acts, "ОБНОВИТЬ", on_test_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    on_test_refresh(NULL);
    return c->scr;
}

static void on_act_power_btn(lv_event_t *e)
{
    (void)e;
    send_power((int)(intptr_t)lv_event_get_user_data(e));
}

static lv_obj_t *create_diag_actuators(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРИВОДЫ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "РУЧНОЕ УПРАВЛЕНИЕ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[6] = {
        "Мощность", "Регулятор", "Флуд-гард", "EQ lock", "Уровень", "Т куба",
    };
    for (int i = 0; i < 6; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "0%", on_act_power_btn, (void *)(intptr_t)0, 0x2A3B4C);
    action_btn(acts, "50%", on_act_power_btn, (void *)(intptr_t)50, 0x8A6B16);
    action_btn(acts, "100%", on_act_power_btn, (void *)(intptr_t)100, 0x8C2A2A);
    lv_obj_t *acts2 = action_row(body, 44);
    action_btn(acts2, "СТОП", on_stop, NULL, 0x8C2A2A);
    action_btn(acts2, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);

    c->status = ui_fut_label(body,
        "E-STOP контролируется контроллером; команды идут через CAN",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));

    c->aux = 7;
    c->timer = lv_timer_create(meas_tick, 1000, c);
    return c->scr;
}

static void locks_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;
    set_lbl(c->lbl[0], tm->estop_active ? "НАЖАТ" : "OK",
            tm->estop_active ? C_RED : C_GREEN);
    set_lbl(c->lbl[1], tm->flood_active ? "АКТИВЕН" : "OK",
            tm->flood_active ? C_ORANGE : C_GREEN);
    set_lbl(c->lbl[2], tm->overflow_latched ? "ЗАЩЁЛКА" : "OK",
            tm->overflow_latched ? C_RED : C_GREEN);
    set_lbl(c->lbl[3], tm->eq_lock_active ? "БЛОК" : "OK",
            tm->eq_lock_active ? C_YELLOW : C_GREEN);
    set_lbl(c->lbl[4], tm->volume_no_flow ? "НЕТ ПОТОКА" : "OK",
            tm->volume_no_flow ? C_YELLOW : C_GREEN);
    lv_label_set_text_fmt(c->lbl[5], "%u %%", (unsigned)tm->lv);
}

static void on_overflow_reset(lv_event_t *e)
{
    (void)e;
    esp_err_t err = hmi_can_enqueue_cmd("{\"cmd\":\"overflow_reset\"}");
    set_status(err == ESP_OK ? "Сброс переполнения отправлен"
                             : "CAN занят (%s)", esp_err_to_name(err));
}

static void on_safety_reset(lv_event_t *e)
{
    (void)e;
    esp_err_t err = hmi_can_enqueue_cmd("{\"cmd\":\"safety_reset\"}");
    set_status(err == ESP_OK ? "Сброс защит отправлен"
                             : "CAN занят (%s)", esp_err_to_name(err));
}

static lv_obj_t *create_diag_locks(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "БЛОКИРОВКИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ГАРДЫ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[6] = {
        "E-STOP", "Флуд", "Переполнение", "EQ lock", "Поток", "Уровень",
    };
    for (int i = 0; i < 6; i++)
        row_item(p, names[i], "—", C_GREEN, &c->lbl[i]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СБРОС ПЕРЕПОЛНЕНИЯ", on_overflow_reset, NULL, 0x8A6B16);
    action_btn(acts, "СБРОС ЗАЩИТ", on_safety_reset, NULL, 0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    locks_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(locks_tick, 1000, c);
    return c->scr;
}

/* ---------- журналы ---------- */

static lv_obj_t *create_log_view(ui_gen_screen_t id, const char *stage,
                                 const char *path)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, stage, &body);
    if (!c) return NULL;
    snprintf(c->sel, sizeof(c->sel), "%s", path);
    lv_obj_t *top = card(body, NULL, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, 34);
    lv_obj_set_style_pad_all(top, 6, 0);
    row_item(top, "Файл", "—", C_MUTED, &c->lbl[0]);

    lv_obj_t *sp = scroll_panel(body);
    lv_obj_t *txt = ui_fut_label(sp, "Чтение...", &cyr_12, C_WHITE);
    lv_obj_set_width(txt, LV_PCT(100));
    lv_label_set_long_mode(txt, LV_LABEL_LONG_WRAP);
    c->lbl[1] = txt;

    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_journal_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    journal_load(c);
    return c->scr;
}

static lv_obj_t *create_diag_journal_events(ui_gen_screen_t id)
{
    return create_log_view(id, "СОБЫТИЯ", HMI_SD_MOUNT_POINT "/logs/events.csv");
}

static lv_obj_t *create_diag_journal_alarms(ui_gen_screen_t id)
{
    return create_log_view(id, "АВАРИИ", HMI_SD_MOUNT_POINT "/logs/alarms.csv");
}

static lv_obj_t *create_diag_journal_can(ui_gen_screen_t id)
{
    return create_log_view(id, "ЖУРНАЛ CAN", HMI_SD_MOUNT_POINT "/logs/can.csv");
}

/* ---------- AI ---------- */

static void ai_status_apply(screen_ctx_t *c)
{
    if (!c) return;
    hmi_prediction_t p = hmi_predictor_predict(HMI_SCR_NONE, HMI_SCR_NONE);
    lv_label_set_text_fmt(c->lbl[0], "%u", (unsigned)hmi_predictor_samples());
    lv_label_set_text_fmt(c->lbl[1], "%.1f %%",
                          (double)(hmi_predictor_accuracy() * 100.0f));
    lv_label_set_text_fmt(c->lbl[2], "%d Б", hmi_predictor_nn_size_bytes());
    lv_label_set_text_fmt(c->lbl[3], "%.2f мс",
                          (double)(p.inference_us / 1000.0f));
}

static void ai_tick(lv_timer_t *t)
{
    ai_status_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_diag_ai_status(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ИИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СТАТИСТИКА ПРЕДИКТОРА", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[4] = {
        "Наблюдений", "Точность", "Размер модели", "Инференс",
    };
    for (int i = 0; i < 4; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body,
        "Модель обучается на переходах между экранами", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    ai_status_apply(c);
    c->timer = lv_timer_create(ai_tick, 2000, c);
    return c->scr;
}

static void ai_predict_apply(screen_ctx_t *c)
{
    if (!c) return;
    ui_target_t cur = ui_nav_current();
    hmi_screen_id_t self = cur.kind == UI_TARGET_GEN ? (hmi_screen_id_t)cur.id
                                                     : HMI_SCR_NONE;
    hmi_prediction_t p = hmi_predictor_predict(HMI_SCR_NONE, self);
    for (int i = 0; i < HMI_PREDICT_TOP_N; i++) {
        if (p.next[i] == HMI_SCR_NONE) {
            lv_label_set_text(c->lbl[i], "—");
        } else {
            set_text_if_changed(c->lbl[i], "%s · %.0f %%",
                                  hmi_screen_name(p.next[i]),
                                  (double)(p.confidence[i] * 100.0f));
        }
    }
}

static void ai_predict_tick(lv_timer_t *t)
{
    ai_predict_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_diag_ai_predict(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРЕДСКАЗАНИЕ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ЧАСТЫЕ ПЕРЕХОДЫ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[3] = { "Вариант 1", "Вариант 2", "Вариант 3" };
    for (int i = 0; i < 3; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    ai_predict_apply(c);
    c->timer = lv_timer_create(ai_predict_tick, 2000, c);
    return c->scr;
}

static void on_ai_log(lv_event_t *e)
{
    (void)e;
    char line[160];
    snprintf(line, sizeof(line), "%lu,samples=%u,acc=%.2f,nn=%d",
             (unsigned long)(esp_timer_get_time() / 1000000ULL),
             (unsigned)hmi_predictor_samples(),
             (double)hmi_predictor_accuracy(), hmi_predictor_nn_size_bytes());
    bool ok = hmi_storage_append_line(HMI_SD_MOUNT_POINT "/logs/ai.csv", line);
    set_status(ok ? "Записано: /sdcard/logs/ai.csv" : "Не удалось записать");
}

static void on_ai_train(lv_event_t *e)
{
    (void)e;
    hmi_predictor_train_tick();
    hmi_predictor_save();
    set_status("Модель дообучена и сохранена в NVS");
}

static void on_ai_reset(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    if (!s_ctx->aux) {
        s_ctx->aux = 1;
        set_status("Нажмите СБРОС ещё раз для подтверждения");
        return;
    }
    s_ctx->aux = 0;
    hmi_predictor_reset();
    hmi_predictor_save();
    set_status("Модель сброшена");
}

static lv_obj_t *create_diag_ai_log(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЖУРНАЛ ИИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ТЕКУЩЕЕ СОСТОЯНИЕ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Наблюдений", "—", C_WHITE, &c->lbl[0]);
    row_item(p, "Точность", "—", C_WHITE, &c->lbl[1]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЗАПИСАТЬ", on_ai_log, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    ai_status_apply(c);
    return c->scr;
}

static lv_obj_t *create_diag_ai_update(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ОБНОВЛЕНИЕ ИИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "УПРАВЛЕНИЕ МОДЕЛЬЮ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Наблюдений", "—", C_WHITE, &c->lbl[0]);
    row_item(p, "Точность", "—", C_WHITE, &c->lbl[1]);
    row_item(p, "Модель", "—", C_WHITE, &c->lbl[2]);
    c->status = ui_fut_label(body, "Сброс требует двух нажатий",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ДООБУЧИТЬ", on_ai_train, NULL, 0x2A6E3B);
    action_btn(acts, "СБРОС", on_ai_reset, NULL, 0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    ai_status_apply(c);
    return c->scr;
}

/* ---------- сеть ---------- */

static void net_can_apply(screen_ctx_t *c)
{
    if (!c) return;
    hmi_link_info_t li;
    hmi_can_get_link_info(&li);
    set_lbl(c->lbl[0], li.can_ok ? "ЕСТЬ" :
            (li.can_ready ? "НЕТ" : "НЕДОСТУПЕН"),
            li.can_ok ? C_GREEN : C_ORANGE);
    set_lbl(c->lbl[1], li.wifi_ok ? "ЕСТЬ" :
            (li.wifi_transport ? "НЕТ ОТВЕТА" : "НЕТ"),
            li.wifi_ok ? C_GREEN : C_MUTED);
    static const char *const src[] = {"—", "CAN", "Wi-Fi"};
    set_lbl(c->lbl[2], li.source <= 2 ? src[li.source] : "—",
            li.source ? C_WHITE : C_ORANGE);
    lv_label_set_text_fmt(c->lbl[3], "%u мс",
                          (unsigned)(li.source == 1 ? li.can_latency_ms :
                                     li.source == 2 ? li.wifi_latency_ms : 0));
    uint32_t age = li.source == 1 ? li.can_age_ms :
                   (li.source == 2 ? li.wifi_age_ms : UINT32_MAX);
    if (li.source && age != UINT32_MAX)
        lv_label_set_text_fmt(c->lbl[4], "%lu мс", (unsigned long)age);
    else
        lv_label_set_text(c->lbl[4], "—");
    lv_label_set_text_fmt(c->lbl[5], "%lu", (unsigned long)li.frames);
    lv_label_set_text_fmt(c->lbl[6], "%lu", (unsigned long)li.rx_errors);
    const char *note = li.source == 1 ? "Данные контроллера идут по CAN." :
        li.source == 2 ? "Резерв: данные контроллера идут по Wi-Fi TCP." :
        "Нет свежих данных ни по CAN, ни по резервному Wi-Fi.";
    set_lbl(c->lbl[8], note, li.source ? C_MUTED : C_ORANGE);
}

static void net_can_tick(lv_timer_t *t)
{
    net_can_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_diag_net_can(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "Связь", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ИСТОЧНИКИ ТЕЛЕМЕТРИИ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[7] = {
        "CAN", "Wi-Fi резерв", "Источник данных", "Задержка", "Возраст данных",
        "Кадров", "Ошибок RX",
    };
    for (int i = 0; i < 7; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->lbl[8] = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->lbl[8], LV_PCT(100));
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    net_can_apply(c);
    c->timer = lv_timer_create(net_can_tick, 1000, c);
    return c->scr;
}

static void net_wifi_apply(screen_ctx_t *c)
{
    hmi_wifi_status_t w;
    hmi_wifi_get_status(&w);
    if (!c) return;
    set_lbl(c->lbl[0], w.connected ? "ПОДКЛЮЧЁН" :
            w.ap_mode ? "ТОЧКА ДОСТУПА" : "НЕТ",
            w.connected ? C_GREEN : (w.ap_mode ? C_YELLOW : C_ORANGE));
    set_lbl(c->lbl[1], w.configured ? "ДА" : "НЕТ",
            w.configured ? C_GREEN : C_MUTED);
    lv_label_set_text(c->lbl[2], w.ssid[0] ? w.ssid : "—");
    lv_label_set_text(c->lbl[3], w.ip[0] ? w.ip : "—");
    bool rl = hmi_wifi_reserve_connected();
    set_lbl(c->lbl[4], rl ? "СОЕДИНЕНИЕ ЕСТЬ" : "НЕТ СОЕДИНЕНИЯ",
            rl ? C_GREEN : C_ORANGE);
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    if (cfg && c->lbl[5]) {
        if (cfg->host[0])
            lv_label_set_text_fmt(c->lbl[5], "%s:%u", cfg->host, (unsigned)cfg->port);
        else
            lv_label_set_text(c->lbl[5], "не настроен");
    }
    int result = atomic_exchange(&s_link_result, 0);
    if (result && c->status)
        lv_label_set_text(c->status, result > 0 ? "Настройки связи сохранены" :
                          "Не удалось сохранить или подключиться");
}

static void net_wifi_tick(lv_timer_t *t)
{
    net_wifi_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *s_lk_ov, *s_lk_host, *s_lk_port, *s_lk_kb;

static void link_edit_close(void)
{
    if (s_lk_ov) { lv_obj_del(s_lk_ov); s_lk_ov = NULL; }
    s_lk_host = s_lk_port = s_lk_kb = NULL;
}

static bool link_host_ok(const char *h)
{
    if (!h || !h[0]) return false;
    size_t n = strlen(h);
    if (n >= 64) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)h[i];
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') || ch == '.' || ch == '-' || ch == '_'))
            return false;
    }
    /* If all characters are digits and dots, validate IPv4 octets. */
    bool numeric = true;
    for (size_t i = 0; i < n; i++)
        if (!((h[i] >= '0' && h[i] <= '9') || h[i] == '.')) numeric = false;
    if (numeric) {
        int dots = 0, octet = 0, digits = 0;
        for (size_t i = 0; i <= n; i++) {
            char ch = i < n ? h[i] : '.';
            if (ch >= '0' && ch <= '9') {
                octet = octet * 10 + (ch - '0');
                digits++;
                if (digits > 3 || octet > 255) return false;
            } else if (ch == '.') {
                if (digits == 0) return false;
                dots++;
                octet = 0;
                digits = 0;
            } else return false;
        }
        if (dots != 4) return false;
    }
    return true;
}

static void link_kb_focus_cb(lv_event_t *e)
{
    lv_obj_t *kb = (lv_obj_t *)lv_event_get_user_data(e);
    if (kb && s_lk_ov) lv_keyboard_set_textarea(kb, lv_event_get_target(e));
}

static void link_edit_save_cb(lv_event_t *e)
{
    (void)e;
    if (!s_lk_host || !s_lk_port || !s_ctx) return;
    const char *host = lv_textarea_get_text(s_lk_host);
    const char *ptxt = lv_textarea_get_text(s_lk_port);
    char *end = NULL;
    long port = strtol(ptxt, &end, 10);
    if (!link_host_ok(host)) {
        if (s_ctx->status) lv_label_set_text(s_ctx->status, "Некорректный IP или имя контроллера");
        return;
    }
    if (!ptxt[0] || !end || *end || port <= 0 || port > 65535) {
        if (s_ctx->status) lv_label_set_text(s_ctx->status, "Порт должен быть 1..65535");
        return;
    }
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    ui_state_job_t job = {0};
    job.kind = UI_ST_LINK;
    snprintf(job.host, sizeof(job.host), "%s", host);
    job.port = (uint16_t)port;
    job.set_wifi = false;
    if (cfg) {
        snprintf(job.wifi_ssid, sizeof(job.wifi_ssid), "%s", cfg->ssid);
        snprintf(job.wifi_pass, sizeof(job.wifi_pass), "%s", cfg->pass);
    }
    s_link_result = 0;
    if (!ui_state_queue_init() || xQueueSend(s_state_q, &job, 0) != pdTRUE) {
        if (s_ctx->status) lv_label_set_text(s_ctx->status, "Очередь занята, попробуйте ещё раз");
        return;
    }
    if (s_ctx->status) lv_label_set_text(s_ctx->status, "Сохранение и переподключение...");
    link_edit_close();
}

static void link_edit_cancel_cb(lv_event_t *e) { (void)e; link_edit_close(); }

static void link_edit_open_cb(lv_event_t *e)
{
    (void)e;
    if (s_lk_ov) return;
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    s_lk_ov = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_lk_ov, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_lk_ov, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_lk_ov, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_lk_ov, 0, 0);
    lv_obj_set_style_radius(s_lk_ov, 0, 0);
    lv_obj_clear_flag(s_lk_ov, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *panel = ui_fut_panel_active(s_lk_ov);
    lv_obj_set_size(panel, 680, 282);
    lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(panel, 12, 0);
    lv_obj_set_style_pad_gap(panel, 6, 0);
    lv_obj_t *title = ui_fut_label(panel, "Адрес контроллера для резервного Wi-Fi", &cyr_18, C_CYAN);
    lv_obj_set_height(title, 26);
    lv_obj_t *rh = lv_obj_create(panel);
    lv_obj_remove_style_all(rh);
    lv_obj_set_size(rh, LV_PCT(100), 46);
    lv_obj_set_flex_flow(rh, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(rh, 8, 0);
    lv_obj_t *hl = ui_fut_label(rh, "IP или имя", &cyr_16, C_MUTED);
    lv_obj_set_width(hl, 130);
    s_lk_host = lv_textarea_create(rh);
    lv_textarea_set_one_line(s_lk_host, true);
    lv_textarea_set_text(s_lk_host, cfg && cfg->host[0] ? cfg->host : "");
    lv_obj_set_flex_grow(s_lk_host, 1);
    lv_obj_set_height(s_lk_host, 44);
    lv_obj_set_style_text_font(s_lk_host, &cyr_16, 0);
    lv_obj_t *rp = lv_obj_create(panel);
    lv_obj_remove_style_all(rp);
    lv_obj_set_size(rp, LV_PCT(100), 46);
    lv_obj_set_flex_flow(rp, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(rp, 8, 0);
    lv_obj_t *pl = ui_fut_label(rp, "TCP порт", &cyr_16, C_MUTED);
    lv_obj_set_width(pl, 130);
    s_lk_port = lv_textarea_create(rp);
    lv_textarea_set_one_line(s_lk_port, true);
    lv_textarea_set_accepted_chars(s_lk_port, "0123456789");
    lv_textarea_set_max_length(s_lk_port, 5);
    char pb[8]; snprintf(pb, sizeof(pb), "%u", (unsigned)(cfg ? cfg->port : 3333));
    lv_textarea_set_text(s_lk_port, pb);
    lv_obj_set_width(s_lk_port, 140);
    lv_obj_set_height(s_lk_port, 44);
    lv_obj_set_style_text_font(s_lk_port, &cyr_16, 0);
    lv_obj_t *acts = action_row(panel, 44);
    action_btn(acts, "СОХРАНИТЬ", link_edit_save_cb, NULL, 0x1D6B3A);
    action_btn(acts, "ОТМЕНА", link_edit_cancel_cb, NULL, 0x2A3B4C);

    s_lk_kb = lv_keyboard_create(s_lk_ov);
    lv_obj_set_size(s_lk_kb, LV_PCT(100), 170);
    lv_obj_align(s_lk_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(s_lk_kb, &cyr_16, 0);
    lv_keyboard_set_mode(s_lk_kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_add_event_cb(s_lk_host, link_kb_focus_cb, LV_EVENT_FOCUSED, s_lk_kb);
    lv_obj_add_event_cb(s_lk_port, link_kb_focus_cb, LV_EVENT_FOCUSED, s_lk_kb);
    lv_obj_add_event_cb(s_lk_kb, link_edit_save_cb, LV_EVENT_READY, NULL);
}

static lv_obj_t *create_diag_net_wifi(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "Wi-Fi", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СОСТОЯНИЕ Wi-Fi", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[6] = {
        "Подключение", "Настроен", "SSID", "IP-адрес", "Резервный канал",
        "Контроллер (резерв)",
    };
    for (int i = 0; i < 6; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "Настройки связи сохраняются в NVS и применяются без перезагрузки",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "АДРЕС КОНТРОЛЛЕРА", link_edit_open_cb, NULL, 0x1D6B3A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    net_wifi_apply(c);
    c->timer = lv_timer_create(net_wifi_tick, 1000, c);
    return c->scr;
}

static lv_obj_t *create_diag_net_api(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "HTTP API", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СЕРВЕР HMI", 1);
    lv_obj_set_width(p, LV_PCT(100));
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    char url[96];
    if (cfg && cfg->host[0])
        snprintf(url, sizeof(url), "http://%s:%u", cfg->host,
                 (unsigned)cfg->port);
    else
        snprintf(url, sizeof(url), "не настроен");
    row_item(p, "Статус", hmi_data_service_ready() ? "РАБОТАЕТ" : "НЕТ",
             hmi_data_service_ready() ? C_GREEN : C_ORANGE, &c->lbl[0]);
    row_item(p, "Адрес", url, C_WHITE, &c->lbl[1]);
    row_item(p, "SD-карта", hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
             hmi_storage_sd_ready() ? C_GREEN : C_ORANGE, &c->lbl[2]);
    row_item(p, "Wi-Fi", hmi_wifi_reserve_connected() ? "РЕЗЕРВ" : "ОСНОВНОЙ",
             C_WHITE, &c->lbl[3]);
    c->status = ui_fut_label(body,
        "Загрузка файлов: /api/hmi-storage/upload/, логи: /api/hmi-storage/logs",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void on_wifi_ping(lv_event_t *e)
{
    (void)e;
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000ULL);
    esp_err_t err = hmi_can_wifi_ping(2000);
    uint32_t dt = (uint32_t)(esp_timer_get_time() / 1000ULL) - t0;
    if (err == ESP_OK)
        set_status("Контроллер ответил за %lu мс", (unsigned long)dt);
    else
        set_status("Нет ответа (%s), %lu мс", esp_err_to_name(err),
                   (unsigned long)dt);
}

static lv_obj_t *create_diag_net_ping(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "PING", &body);
    if (!c) return NULL;
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    lv_obj_t *p = card(body, "ПРОВЕРКА СВЯЗИ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Контроллер", (cfg && cfg->host[0]) ? cfg->host : "не настроен",
             C_WHITE, &c->lbl[0]);
    row_item(p, "Результат", "не проверялся", C_MUTED, &c->lbl[1]);
    c->status = ui_fut_label(body, "Проверка резервного канала: ответ PONG с номером запроса",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПРОВЕРИТЬ", on_wifi_ping, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void on_diag_export(lv_event_t *e)
{
    (void)e;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!tm) return;
    cJSON *root = cJSON_CreateObject();
    if (!root) return;
    hmi_link_info_t li;
    hmi_can_get_link_info(&li);
    uint32_t rx = li.rx_errors, frames = li.frames;
    uint16_t lat = li.source == 1 ? li.can_latency_ms :
                   (li.source == 2 ? li.wifi_latency_ms : 0);
    bool link = li.can_ok;
    hmi_wifi_status_t w;
    hmi_wifi_get_status(&w);
    cJSON_AddNumberToObject(root, "uptime_s", (double)(esp_timer_get_time() / 1000000ULL));
    cJSON_AddBoolToObject(root, "can_link", link);
    cJSON_AddBoolToObject(root, "wifi_link", li.wifi_ok);
    cJSON_AddNumberToObject(root, "link_source", li.source);
    cJSON_AddNumberToObject(root, "can_frames", frames);
    cJSON_AddNumberToObject(root, "can_rx_err", rx);
    cJSON_AddNumberToObject(root, "can_latency_ms", lat);
    cJSON_AddNumberToObject(root, "tc", (double)tm->tc);
    cJSON_AddNumberToObject(root, "ts", (double)tm->ts);
    cJSON_AddNumberToObject(root, "power", (double)tm->p);
    cJSON_AddBoolToObject(root, "estop", tm->estop_active);
    cJSON_AddBoolToObject(root, "flood", tm->flood_active);
    cJSON_AddBoolToObject(root, "overflow_latched", tm->overflow_latched);
    cJSON_AddBoolToObject(root, "sd_ready", hmi_storage_sd_ready());
    cJSON_AddBoolToObject(root, "wifi_connected", w.connected);
    cJSON_AddNumberToObject(root, "heap_kb", (double)(tm->heap / 1024u));
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    bool ok = txt && hmi_storage_write_file(
        HMI_SD_MOUNT_POINT "/logs/diagnostics.json", txt, strlen(txt));
    if (txt) cJSON_free(txt);
    set_status(ok ? "Экспорт: /sdcard/logs/diagnostics.json"
                  : "Не удалось записать диагностику");
}

static lv_obj_t *create_diag_export(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЭКСПОРТ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СОСТОЯНИЕ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "CAN", hmi_telemetry_get()->link ? "ЕСТЬ" : "НЕТ",
             hmi_telemetry_get()->link ? C_GREEN : C_ORANGE, &c->lbl[0]);
    row_item(p, "SD", hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
             hmi_storage_sd_ready() ? C_GREEN : C_ORANGE, &c->lbl[1]);
    row_item(p, "HTTP API", hmi_data_service_ready() ? "РАБОТАЕТ" : "НЕТ",
             hmi_data_service_ready() ? C_GREEN : C_ORANGE, &c->lbl[2]);
    c->status = ui_fut_label(body, "Экспорт в /sdcard/logs/diagnostics.json",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ЭКСПОРТ", on_diag_export, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ======================= система ======================= */

static void on_theme_pick(lv_event_t *e)
{
    static const uint32_t colors[] = {
        UI_HMI_BG_DEEP, 0x101826, 0x1A1020, 0x0E1A14, 0x1A1A10,
    };
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= 5) return;
    char buf[16];
    snprintf(buf, sizeof(buf), "%06lX", (unsigned long)colors[i]);
    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/logs/ui_theme.txt",
                                     buf, strlen(buf));
    s_theme_loaded = false;
    if (s_ctx) theme_apply(s_ctx->scr);
    set_status(ok ? "Тема применена: #%s" : "Не удалось сохранить тему", buf);
}

static lv_obj_t *create_sys_theme(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ТЕМА", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ЦВЕТ ФОНА", 1);
    lv_obj_set_width(p, LV_PCT(100));
    char cur[40];
    snprintf(cur, sizeof(cur), "Текущий: #%06lX",
             (unsigned long)theme_bg());
    row_item(p, "Активная тема", cur, C_WHITE, &c->lbl[0]);
    lv_obj_t *acts = action_row(body, 44);
    for (int i = 0; i < 5; i++) {
        char label[8];
        snprintf(label, sizeof(label), "%d", i + 1);
        action_btn(acts, label, on_theme_pick, (void *)(intptr_t)i,
                   i == 0 ? 0x101826 : 0x203040 + (uint32_t)i * 0x081008);
    }
    lv_obj_t *acts2 = action_row(body, 44);
    action_btn(acts2, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    c->status = ui_fut_label(body, "Тема сохраняется в /sdcard/logs/ui_theme.txt",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    return c->scr;
}

/* EXIO2 — цифровой выход. Промежуточные значения задаём прозрачностью
 * чёрного слоя, не меняя частоту обмена по I²C. */
static void apply_display(void)
{
    ui_fut_set_text_size(s_display.text_size);
    ui_gestures_configure(s_display.gestures & 1, s_display.gestures & 2,
                          s_display.gestures & 4);
    lv_obj_set_style_bg_opa(s_dimmer, (100 - s_display.brightness) * 255 / 100, 0);
    if (s_display.brightness == 100) lv_obj_add_flag(s_dimmer, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(s_dimmer, LV_OBJ_FLAG_HIDDEN);
}

static void on_wake(lv_event_t *e)
{
    (void)e;
    if (waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_LCD_BL, true) != ESP_OK)
        return; // Следующее касание повторит попытку.
    lv_obj_clear_flag(s_dimmer, LV_OBJ_FLAG_CLICKABLE);
    apply_display();
}

static void display_init(void)
{
    if (s_dimmer) return;
    nvs_handle_t h;
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        display_settings_t v;
        size_t n = sizeof(v);
        if (nvs_get_blob(h, "display", &v, &n) == ESP_OK && n == sizeof(v) &&
            v.version == 1 && v.brightness >= 30 && v.brightness <= 100 &&
            v.text_size <= 2 && v.gestures <= 7)
            s_display = v;
        nvs_close(h);
    }
    s_dimmer = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_dimmer);
    lv_obj_set_size(s_dimmer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_dimmer, lv_color_black(), 0);
    lv_obj_clear_flag(s_dimmer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE |
                      LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(s_dimmer, on_wake, LV_EVENT_RELEASED, NULL);
    apply_display();
}

static bool sleep_allowed(void)
{
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    return controls_allowed(tm) && tm->sa && !tm->run && !tm->pause &&
           !tm->flood_active && !tm->overflow_latched && !tm->volume_overflow &&
           !tm->volume_no_flow && !s_eq_test_timer;
}

static void on_sleep(lv_event_t *e)
{
    (void)e;
    if (!sleep_allowed()) {
        set_status("Сон доступен в ожидании при исправной связи и без аварий");
        return;
    }
    if (waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_LCD_BL, false) != ESP_OK) {
        set_status("Не удалось выключить подсветку");
        return;
    }
    lv_obj_move_foreground(s_dimmer);
    lv_obj_clear_flag(s_dimmer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_dimmer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(s_dimmer, LV_OPA_COVER, 0);
}

static void display_saved(lv_timer_t *timer)
{
    if (lv_obj_has_flag(s_dimmer, LV_OBJ_FLAG_CLICKABLE) && !sleep_allowed())
        on_wake(NULL);
    screen_ctx_t *c = timer->user_data;
    int state = atomic_exchange(&s_display_result, 0);
    if (state && c == s_ctx)
        set_status(state > 0 ? "Настройки сохранены" : "Ошибка записи в память");
}

static void save_display(void)
{
    ui_state_job_t job = { .kind = UI_ST_DISPLAY, .display = s_display };
    s_display_result = 0;
    if (!ui_state_queue_init() || xQueueSend(s_state_q, &job, 0) != pdTRUE)
        set_status("Изменено до перезагрузки: очередь занята");
    else set_status("Сохранение…");
}

static screen_ctx_t *display_page(ui_gen_screen_t id, lv_obj_t **panel, const char *hint)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "Интерфейс", &body);
    if (!c) return NULL;
    *panel = card(body, hint, 1);
    lv_obj_set_width(*panel, LV_PCT(100));
    lv_obj_set_style_pad_all(*panel, 18, 0);
    lv_obj_set_style_pad_gap(*panel, 12, 0);
    c->status = ui_fut_label(body, "Изменения сохраняются автоматически", &cyr_16, C_MUTED);
    c->timer = lv_timer_create(display_saved, 200, c);
    s_display_result = 0;
    return c;
}

static void brightness_event(lv_event_t *e)
{
    if (!s_ctx) return;
    s_display.brightness = lv_slider_get_value(lv_event_get_target(e));
    lv_label_set_text_fmt(s_ctx->lbl[0], "%d %%", (int)s_display.brightness);
    apply_display();
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) save_display();
}

static lv_obj_t *create_sys_brightness(ui_gen_screen_t id)
{
    lv_obj_t *panel;
    screen_ctx_t *c = display_page(id, &panel, "Яркость изображения");
    if (!c) return NULL;
    c->lbl[0] = ui_fut_label(panel, "", &cyr_28, C_CYAN);
    lv_label_set_text_fmt(c->lbl[0], "%d %%", (int)s_display.brightness);
    lv_obj_t *row = tile_row(panel, 54);
    lv_obj_set_style_pad_hor(row, 18, 0);
    lv_obj_t *slider = lv_slider_create(row);
    lv_obj_set_flex_grow(slider, 1);
    lv_obj_set_height(slider, 14);
    lv_slider_set_range(slider, 30, 100);
    lv_slider_set_value(slider, s_display.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(slider, C_CYAN, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, C_CYAN, LV_PART_KNOB);
    lv_obj_set_ext_click_area(slider, 12);
    lv_obj_add_event_cb(slider, brightness_event, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, brightness_event, LV_EVENT_RELEASED, NULL);
    ui_fut_label(panel, "Затемнение программное. Для пробуждения коснитесь экрана.", &cyr_16, C_MUTED);
    action_btn(action_row(panel, 48), "Выключить подсветку до касания", on_sleep, NULL, 0x24515B);
    return c->scr;
}

static void font_preview(screen_ctx_t *c)
{
    const lv_font_t *fonts[] = {&cyr_18, &cyr_20, &cyr_24};
    lv_obj_set_style_text_font(c->lbl[0], fonts[s_display.text_size], 0);
    for (int i = 0; i < 3; ++i)
        lv_obj_set_style_bg_color(c->lbl[i+1], lv_color_hex(
            i == s_display.text_size ? 0x126255 : 0x25394F), 0);
}

static void on_font(lv_event_t *e)
{
    if (!s_ctx) return;
    s_display.text_size = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    apply_display();
    font_preview(s_ctx);
    save_display();
}

static lv_obj_t *create_sys_font(ui_gen_screen_t id)
{
    lv_obj_t *panel;
    screen_ctx_t *c = display_page(id, &panel, "Текст карточек и разделов меню");
    if (!c) return NULL;
    c->lbl[0] = ui_fut_label(panel, "Ректификация", &cyr_20, C_CYAN);
    lv_obj_set_height(c->lbl[0], 40);
    ui_fut_label(panel, "Размер показаний и аварийных кнопок не меняется.", &cyr_16, C_MUTED);
    lv_obj_t *row = action_row(panel, 52);
    const char *names[] = {"Компактный", "Обычный", "Крупный"};
    for (int i = 0; i < 3; ++i)
        c->lbl[i+1] = action_btn(row, names[i], on_font, (void *)(intptr_t)i, UI_GLASS);
    font_preview(c);
    return c->scr;
}

static void on_gesture_option(lv_event_t *e)
{
    uint8_t bit = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    if (lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)) s_display.gestures |= bit;
    else s_display.gestures &= ~bit;
    apply_display();
    save_display();
}

static lv_obj_t *create_sys_input(ui_gen_screen_t id)
{
    lv_obj_t *panel;
    screen_ctx_t *c = display_page(id, &panel, "Управление касанием");
    if (!c) return NULL;
    const char *names[] = {"Влево и вправо: история и вкладки",
                            "От верхнего края: шторка", "От нижнего края: быстрые переходы"};
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *row = tile_row(panel, 56);
        lv_obj_set_flex_grow(ui_fut_label(row, names[i], &cyr_18, C_WHITE), 1);
        lv_obj_t *sw = lv_switch_create(row);
        lv_obj_set_size(sw, 80, 44);
        lv_obj_set_style_bg_color(sw, C_CYAN, LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (s_display.gestures & (1u << i)) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, on_gesture_option, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)(1u << i));
    }
    return c->scr;
}

static bool roles_ensure(void)
{
    char buf[64];
    if (hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/roles.json",
                              buf, sizeof(buf)) > 0) return true;
    const char *def = "[{\"name\":\"Оператор\",\"rights\":\"run,stop\"},"
                      "{\"name\":\"Технолог\",\"rights\":\"run,stop,recipes\"},"
                      "{\"name\":\"Инженер\",\"rights\":\"all\"}]";
    return hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/roles.json",
                                  def, strlen(def));
}

static void roles_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    roles_ensure();
    char *buf = (char *)malloc(1025);
    if (!buf) return;
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/roles.json",
                                     buf, 1024);
    buf[n] = '\0';
    cJSON *doc = n ? cJSON_Parse(buf) : NULL;
    free(buf);
    int shown = 0;
    if (cJSON_IsArray(doc)) {
        cJSON *it = NULL;
        cJSON_ArrayForEach(it, doc) {
            if (shown >= 8) break;
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(it, "name");
            const cJSON *rights = cJSON_GetObjectItemCaseSensitive(it, "rights");
            lv_label_set_text(c->lbl[shown],
                              cJSON_IsString(name) ? name->valuestring : "—");
            if (shown == 0 && c->lbl[8])
                lv_label_set_text(c->lbl[8],
                                  cJSON_IsString(rights) ? rights->valuestring : "—");
            shown++;
        }
    }
    if (doc) cJSON_Delete(doc);
    for (int i = shown; i < 8; i++)
        if (c->lbl[i]) lv_label_set_text(c->lbl[i], "—");
}

static lv_obj_t *create_sys_roles_list(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "РОЛИ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "РОЛИ ИЗ /sdcard/config/roles.json", 1);
    lv_obj_set_width(p, LV_PCT(100));
    for (int i = 0; i < 8; i++)
        row_item(p, "Роль", "—", C_WHITE, &c->lbl[i]);
    row_item(p, "Права первой роли", "—", C_MUTED, &c->lbl[8]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    roles_tick(&(lv_timer_t){ .user_data = c });
    return c->scr;
}

static lv_obj_t *create_sys_roles_rights(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРАВА", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "МАТРИЦА ПРАВ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[6] = {
        "Запуск процесса", "Остановка", "Рецепты", "Калибровка",
        "Настройки", "OTA",
    };
    static const char *vals[6] = {
        "Оператор/Технолог/Инженер", "Оператор/Технолог/Инженер",
        "Технолог/Инженер", "Инженер", "Технолог/Инженер", "Инженер",
    };
    for (int i = 0; i < 6; i++)
        row_item(p, names[i], vals[i], C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body,
        "Права хранятся в /sdcard/config/roles.json", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void on_pin_apply(float v, void *ud)
{
    (void)ud;
    char buf[16];
    snprintf(buf, sizeof(buf), "%04d", (int)v);
    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/pin.txt",
                                     buf, strlen(buf));
    set_status(ok ? "PIN сохранён" : "Не удалось сохранить PIN");
}

static void on_pin_edit(lv_event_t *e)
{
    (void)e;
    ui_fut_edit_value("PIN (4 цифры)", 0, 0, 9999, 0, "", on_pin_apply, NULL);
}

static lv_obj_t *create_sys_roles_pin(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "PIN", &body);
    if (!c) return NULL;
    char buf[16] = {0};
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/pin.txt",
                                     buf, sizeof(buf) - 1);
    lv_obj_t *p = card(body, "КОД ДОСТУПА", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "PIN", n ? "****" : "не задан",
             n ? C_GREEN : C_ORANGE, &c->lbl[0]);
    c->status = ui_fut_label(body, "PIN хранится в /sdcard/config/pin.txt",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ИЗМЕНИТЬ", on_pin_edit, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void on_permanent_toggle(lv_event_t *e)
{
    (void)e;
    char buf[8] = {0};
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/session.txt",
                                     buf, sizeof(buf) - 1);
    bool on = n > 0 && buf[0] == '1';
    const char *v = on ? "0" : "1";
    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/session.txt",
                                     v, 1);
    if (s_ctx && s_ctx->lbl[0])
        lv_label_set_text(s_ctx->lbl[0], !on ? "ВКЛ" : "ВЫКЛ");
    set_status(ok ? (!on ? "Постоянная сессия включена"
                         : "Постоянная сессия выключена")
                  : "Не удалось сохранить настройку");
}

static lv_obj_t *create_sys_roles_permanent(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "СЕССИЯ", &body);
    if (!c) return NULL;
    char buf[8] = {0};
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/session.txt",
                                     buf, sizeof(buf) - 1);
    lv_obj_t *p = card(body, "ПОСТОЯННАЯ СЕССИЯ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Состояние", (n && buf[0] == '1') ? "ВКЛ" : "ВЫКЛ",
             (n && buf[0] == '1') ? C_GREEN : C_MUTED, &c->lbl[0]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПЕРЕКЛЮЧИТЬ", on_permanent_toggle, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- бэкап / восстановление / заводские ---------- */

static void on_backup_create(lv_event_t *e)
{
    (void)e;
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    cJSON *root = cJSON_CreateObject();
    if (!root || !cfg) { if (root) cJSON_Delete(root); return; }
    cJSON_AddStringToObject(root, "link_host", cfg->host);
    cJSON_AddNumberToObject(root, "link_port", cfg->port);
    cJSON_AddStringToObject(root, "ssid", cfg->ssid);
    cJSON_AddStringToObject(root, "controller_version",
                            tm ? tm->version : "");
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    char path[UI_GEN_PATH_LEN];
    snprintf(path, sizeof(path), HMI_SD_MOUNT_POINT "/backup/backup_%lu.json",
             (unsigned long)(esp_timer_get_time() / 1000000ULL));
    bool ok = txt && hmi_storage_write_file(path, txt, strlen(txt));
    if (txt) cJSON_free(txt);
    set_status(ok ? "Бэкап создан: %s" : "Не удалось создать бэкап", path);
}

static void on_restore_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    char *buf = (char *)malloc(4097);
    if (!buf) return;
    size_t n = hmi_storage_read_file(s_ctx->sel, buf, 4096);
    buf[n] = '\0';
    cJSON *doc = n ? cJSON_Parse(buf) : NULL;
    free(buf);
    if (!doc) { set_status("Файл повреждён: %s", s_ctx->files[i]); return; }
    const cJSON *host = cJSON_GetObjectItemCaseSensitive(doc, "link_host");
    const cJSON *port = cJSON_GetObjectItemCaseSensitive(doc, "link_port");
    const cJSON *ssid = cJSON_GetObjectItemCaseSensitive(doc, "ssid");
    if (!cJSON_IsString(host)) {
        cJSON_Delete(doc);
        set_status("Это не бэкап HMI: %s", s_ctx->files[i]);
        return;
    }
    hmi_link_cfg_t cfg = *hmi_link_cfg_get();
    snprintf(cfg.host, sizeof(cfg.host), "%s", host->valuestring);
    if (cJSON_IsNumber(port)) cfg.port = (uint16_t)port->valuedouble;
    if (cJSON_IsString(ssid))
        snprintf(cfg.ssid, sizeof(cfg.ssid), "%s", ssid->valuestring);
    cJSON_Delete(doc);
    ui_state_job_t job = {0};
    job.kind = UI_ST_LINK;
    snprintf(job.host, sizeof(job.host), "%s", cfg.host);
    job.port = cfg.port;
    job.set_wifi = true;
    snprintf(job.wifi_ssid, sizeof(job.wifi_ssid), "%s", cfg.ssid);
    snprintf(job.wifi_pass, sizeof(job.wifi_pass), "%s", cfg.pass);
    s_link_result = 0;
    if (!ui_state_queue_init() || xQueueSend(s_state_q, &job, 0) != pdTRUE)
        set_status("Очередь занята, попробуйте ещё раз");
    else
        set_status("Восстановлено, применяю настройки связи...");
}

static lv_obj_t *create_sys_io_backup(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "БЭКАП", &body);
    if (!c) return NULL;
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    lv_obj_t *p = card(body, "ЧТО ПОПАДЁТ В БЭКАП", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Хост контроллера", cfg ? cfg->host : "—", C_WHITE, &c->lbl[0]);
    row_item(p, "Порт", "—", C_WHITE, &c->lbl[1]);
    lv_label_set_text_fmt(c->lbl[1], "%u", cfg ? (unsigned)cfg->port : 0);
    row_item(p, "SSID", cfg ? cfg->ssid : "—", C_WHITE, &c->lbl[2]);
    c->status = ui_fut_label(body, "Файлы: /sdcard/backup/*.json",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СОЗДАТЬ БЭКАП", on_backup_create, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_sys_io_restore(ui_gen_screen_t id)
{
    return files_screen(id, HMI_SD_MOUNT_POINT "/backup", ".json",
                        "ВОССТАНОВЛЕНИЕ", on_restore_pick);
}

static void on_factory_confirm(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    if (!s_ctx->aux) {
        s_ctx->aux = 1;
        set_status("Повторное нажатие сбросит настройки всех 8 режимов");
        return;
    }
    s_ctx->aux = 0;
    int ok = 0;
    for (int m = 0; m < 8; m++) {
        char json[80];
        snprintf(json, sizeof(json),
                 "{\"cmd\":\"mode_settings_reset\",\"mode\":%d}", m);
        if (hmi_can_enqueue_cmd(json) == ESP_OK) ok++;
    }
    hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/session.txt", "0", 1);
    set_status("Сброшено режимов: %d из 8 (файлы SD сохранены)", ok);
}

static lv_obj_t *create_sys_io_factory(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЗАВОДСКИЕ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СБРОС НАСТРОЕК РЕЖИМОВ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Режимов в сбросе", "8", C_WHITE, &c->lbl[0]);
    row_item(p, "Файлы на SD", "не удаляются", C_MUTED, &c->lbl[1]);
    c->status = ui_fut_label(body, "Требуется подтверждение двумя нажатиями",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "СБРОСИТЬ", on_factory_confirm, NULL, 0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- обновление ---------- */

static void ota_show_state(screen_ctx_t *c)
{
    uint8_t state = 0, progress = 0;
    hmi_can_get_ota(&state, &progress);
    uint8_t err = hmi_can_get_ota_error();
    if (c && c->lbl[0])
        set_text_if_changed(c->lbl[0], "state %u · %u %% · err %u",
                              (unsigned)state, (unsigned)progress,
                              (unsigned)err);
}

static void on_ctrl_ota_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    esp_err_t err = hmi_can_ota_file(s_ctx->sel);
    set_status(err == ESP_OK ? "OTA контроллера запущена: %s"
                             : "Ошибка OTA %s (%s)",
               s_ctx->files[i], esp_err_to_name(err));
    ota_show_state(s_ctx);
}

static lv_obj_t *create_sys_update_ctrl(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРОШИВКА КОНТРОЛЛЕРА", &body);
    if (!c) return NULL;
    snprintf(c->dir, sizeof(c->dir), "%s", HMI_SD_MOUNT_POINT "/firmware");
    snprintf(c->ext, sizeof(c->ext), "%s", ".bin");
    c->file_cb = on_ctrl_ota_pick;
    lv_obj_t *top = card(body, NULL, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, 34);
    row_item(top, "OTA", "—", C_WHITE, &c->lbl[0]);
    ota_show_state(c);
    c->list = scroll_panel(body);
    files_rebuild(c);
    c->status = ui_fut_label(body, "Файлы: /sdcard/firmware/*.bin",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    c->timer = lv_timer_create((lv_timer_cb_t)NULL, 1000, c);
    if (c->timer) { lv_timer_del(c->timer); c->timer = NULL; }
    return c->scr;
}

static bool hmi_ota_from_file(const char *path, char *msg, size_t cap)
{
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) { snprintf(msg, cap, "Нет OTA-раздела"); return false; }
    const size_t cap_bytes = 3 * 1024 * 1024;
    char *buf = (char *)heap_caps_malloc(cap_bytes, MALLOC_CAP_SPIRAM);
    if (!buf) buf = (char *)malloc(cap_bytes);
    if (!buf) { snprintf(msg, cap, "Нет памяти для образа"); return false; }
    size_t n = hmi_storage_read_file(path, buf, cap_bytes - 1);
    if (n < 1024) {
        free(buf);
        snprintf(msg, cap, "Файл пуст или не читается");
        return false;
    }
    esp_ota_handle_t h = 0;
    esp_err_t err = esp_ota_begin(part, n, &h);
    if (err == ESP_OK) err = esp_ota_write(h, buf, n);
    if (err == ESP_OK) err = esp_ota_end(h);
    if (err == ESP_OK) err = esp_ota_set_boot_partition(part);
    free(buf);
    if (err != ESP_OK) {
        snprintf(msg, cap, "OTA ошибка: %s", esp_err_to_name(err));
        return false;
    }
    snprintf(msg, cap, "Образ записан (%u КБ). Перезагрузите HMI",
             (unsigned)(n / 1024));
    return true;
}

static void on_hmi_ota_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx) return;
    set_sel_from_index(s_ctx, i);
    if (!s_ctx->aux) {
        s_ctx->aux = 1;
        set_status("Нажмите файл ещё раз для прошивки %s", s_ctx->files[i]);
        return;
    }
    s_ctx->aux = 0;
    char msg[96];
    set_status("Запись образа...");
    bool ok = hmi_ota_from_file(s_ctx->sel, msg, sizeof(msg));
    set_status("%s", msg);
    if (ok && s_ctx->lbl[0]) lv_label_set_text(s_ctx->lbl[0], "ГОТОВО");
}

static lv_obj_t *create_sys_update_hmi(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРОШИВКА HMI", &body);
    if (!c) return NULL;
    snprintf(c->dir, sizeof(c->dir), "%s", HMI_SD_MOUNT_POINT "/firmware");
    snprintf(c->ext, sizeof(c->ext), "%s", ".bin");
    c->file_cb = on_hmi_ota_pick;
    const esp_partition_t *run = esp_ota_get_running_partition();
    lv_obj_t *top = card(body, NULL, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, 34);
    row_item(top, "Раздел", run ? run->label : "—", C_WHITE, &c->lbl[0]);
    c->list = scroll_panel(body);
    files_rebuild(c);
    c->status = ui_fut_label(body,
        "Выберите .bin из /sdcard/firmware; первое нажатие — подтверждение",
        &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void update_check_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    if (!c) return;
    char ver[64];
    version_get(ver, sizeof(ver));
    lv_label_set_text(c->lbl[1], ver);
    ota_show_state(c);
}

static lv_obj_t *create_sys_update_check(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПРОВЕРКА ОБНОВЛЕНИЙ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ВЕРСИИ И OTA", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "HMI", esp_app_get_description()->version, C_WHITE, &c->lbl[0]);
    row_item(p, "Контроллер", "—", C_WHITE, &c->lbl[1]);
    row_item(p, "OTA", "—", C_WHITE, &c->lbl[2]);
    row_item(p, "Загрузочный раздел",
             esp_ota_get_running_partition()->label, C_WHITE, &c->lbl[3]);
    c->status = ui_fut_label(body, "Опрос контроллера каждые 3 с",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    update_check_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(update_check_tick, 3000, c);
    return c->scr;
}

static void on_rollback_confirm(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    if (!s_ctx->aux) {
        s_ctx->aux = 1;
        set_status("Повторное нажатие переключит раздел и перезагрузит HMI");
        return;
    }
    const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
    if (!other) { set_status("Нет второго OTA-раздела"); return; }
    esp_err_t err = esp_ota_set_boot_partition(other);
    if (err != ESP_OK) { set_status("Ошибка: %s", esp_err_to_name(err)); return; }
    set_status("Раздел %s активен, перезагрузка...", other->label);
    vTaskDelay(pdMS_TO_TICKS(400));
    esp_restart();
}

static lv_obj_t *create_sys_update_rollback(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ОТКАТ", &body);
    if (!c) return NULL;
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
    lv_obj_t *p = card(body, "РАЗДЕЛЫ OTA", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Текущий", run ? run->label : "—", C_GREEN, &c->lbl[0]);
    row_item(p, "Альтернативный", other ? other->label : "—", C_WHITE,
             &c->lbl[1]);
    c->status = ui_fut_label(body, "Откат требует подтверждения",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОТКАТ + ПЕРЕЗАГРУЗКА", on_rollback_confirm, NULL, 0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- HTTP API ---------- */

static lv_obj_t *create_sys_api_endpoints(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ENDPOINTS", &body);
    if (!c) return NULL;
    lv_obj_t *sp = scroll_panel(body);
    static const char *eps[] = {
        "GET  /api/hmi-storage/status",
        "GET  /api/hmi-storage/manifest",
        "GET  /api/hmi-storage/file",
        "GET  /api/hmi-storage/logs",
        "GET  /api/hmi-storage/db/export",
        "POST /api/hmi-storage/db/backup",
        "GET  /api/hmi-storage/db/backup/*",
        "POST /api/hmi-storage/upload/*",
        "PUT  /api/hmi-storage/upload/*",
        "GET  /api/hmi-storage/upload/*",
        "POST /api/hmi-storage/wifi",
    };
    for (size_t i = 0; i < sizeof(eps) / sizeof(eps[0]); i++)
        ui_fut_label(sp, eps[i], &cyr_14, C_WHITE);
    c->status = ui_fut_label(body,
        hmi_data_service_ready() ? "HTTP-сервер работает" : "HTTP-сервер не запущен",
        &cyr_14, hmi_data_service_ready() ? C_GREEN : C_ORANGE);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_sys_api_rate(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЛИМИТЫ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ОГРАНИЧЕНИЯ HTTP API", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[5] = {
        "Чанк загрузки", "Активных загрузок", "Простой загрузки",
        "Чтение логов", "Чанк БД",
    };
    static const char *vals[5] = {
        "16 КБ", "4", "5 мин", "16 КБ", "16 КБ",
    };
    for (int i = 0; i < 5; i++)
        row_item(p, names[i], vals[i], C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "Значения из hmi_data_service.c",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_sys_api_clients(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "КЛИЕНТЫ", &body);
    if (!c) return NULL;
    hmi_wifi_status_t w;
    hmi_wifi_get_status(&w);
    const hmi_link_cfg_t *cfg = hmi_link_cfg_get();
    lv_obj_t *p = card(body, "ПОДКЛЮЧЕНИЯ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Wi-Fi", w.connected ? "ПОДКЛЮЧЁН" :
             w.ap_mode ? "AP" : "НЕТ",
             w.connected ? C_GREEN : C_ORANGE, &c->lbl[0]);
    row_item(p, "IP HMI", w.ip[0] ? w.ip : "—", C_WHITE, &c->lbl[1]);
    row_item(p, "Сервер", hmi_data_service_ready() ? "РАБОТАЕТ" : "НЕТ",
             hmi_data_service_ready() ? C_GREEN : C_ORANGE, &c->lbl[2]);
    char url[96];
    snprintf(url, sizeof(url), "%s:%u", cfg ? cfg->host : "—",
             cfg ? (unsigned)cfg->port : 0);
    row_item(p, "Контроллер", url, C_WHITE, &c->lbl[3]);
    row_item(p, "Слотов загрузки", "4", C_WHITE, &c->lbl[4]);
    const char *ap_pass = w.ap_mode ? hmi_wifi_setup_ap_password() : "";
    row_item(p, "Точка доступа", w.ap_mode ? hmi_wifi_setup_ap_ssid() : "выкл",
             w.ap_mode ? C_YELLOW : C_MUTED, NULL);
    row_item(p, "Пароль AP", w.ap_mode && ap_pass[0] ? ap_pass : "—",
             C_WHITE, NULL);
    c->status = ui_fut_label(body,
        w.ap_mode ? "AP доступна 10 минут. Пароль показывается только здесь."
                  : (hmi_data_service_ready() ? "HTTP-сервер работает" : "HTTP-сервер не запущен"),
        &cyr_14, w.ap_mode ? C_CYAN : C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- язык и единицы ---------- */

static void lang_set(const char *code)
{
    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/lang.txt",
                                     code, strlen(code));
    set_status(ok ? "Язык сохранён: %s" : "Не удалось сохранить язык", code);
}

static void on_lang_ru(lv_event_t *e) { (void)e; lang_set("ru"); }
static void on_lang_en(lv_event_t *e) { (void)e; lang_set("en"); }

static lv_obj_t *create_sys_lang_ru(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "РУССКИЙ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ЯЗЫК ИНТЕРФЕЙСА", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Текущий", "РУССКИЙ", C_GREEN, &c->lbl[0]);
    row_item(p, "Файл", "/sdcard/config/lang.txt", C_MUTED, &c->lbl[1]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ВЫБРАТЬ", on_lang_ru, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static lv_obj_t *create_sys_lang_en(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ENGLISH", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "INTERFACE LANGUAGE", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Current", "ENGLISH", C_GREEN, &c->lbl[0]);
    row_item(p, "File", "/sdcard/config/lang.txt", C_MUTED, &c->lbl[1]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "SELECT", on_lang_en, NULL, 0x2A6E3B);
    action_btn(acts, "BACK", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void date_tick(lv_timer_t *t)
{
    screen_ctx_t *c = (screen_ctx_t *)t->user_data;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    if (!c || !tm) return;
    if (tm->epoch_s) {
        time_t tt = (time_t)tm->epoch_s;
        struct tm tmv;
        localtime_r(&tt, &tmv);
        char buf[48];
        strftime(buf, sizeof(buf), "%d.%m.%Y %H:%M:%S", &tmv);
        lv_label_set_text(c->lbl[0], buf);
        set_lbl(c->lbl[1], "источник: контроллер", C_GREEN);
    } else {
        lv_label_set_text(c->lbl[0], "время не синхронизировано");
        set_lbl(c->lbl[1], "epoch не приходит по CAN", C_ORANGE);
    }
    char up[24];
    fmt_uptime((uint32_t)(esp_timer_get_time() / 1000000ULL), up, sizeof(up));
    lv_label_set_text(c->lbl[2], up);
}

static lv_obj_t *create_sys_lang_date(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ДАТА / ВРЕМЯ", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ЧАСЫ HMI", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Время", "—", C_WHITE, &c->lbl[0]);
    lv_obj_set_style_text_font(c->lbl[0], &cyr_20, 0);
    row_item(p, "Источник", "—", C_MUTED, &c->lbl[1]);
    row_item(p, "Наработка", "—", C_WHITE, &c->lbl[2]);
    c->status = ui_fut_label(body, "Время обновляется из телеметрии",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    date_tick(&(lv_timer_t){ .user_data = c });
    c->timer = lv_timer_create(date_tick, 1000, c);
    return c->scr;
}

static void on_units_toggle(lv_event_t *e)
{
    (void)e;
    char buf[16] = {0};
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/units.txt",
                                     buf, sizeof(buf) - 1);
    bool metric = !(n >= 7 && strcmp(buf, "imperial") == 0);
    const char *v = metric ? "imperial" : "metric";
    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/config/units.txt",
                                     v, strlen(v));
    if (s_ctx && s_ctx->lbl[0])
        lv_label_set_text(s_ctx->lbl[0], metric ? "ИМПЕРСКИЕ" : "МЕТРИЧЕСКИЕ");
    set_status(ok ? "Единицы сохранены: %s" : "Не удалось сохранить", v);
}

static lv_obj_t *create_sys_lang_units(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЕДИНИЦЫ", &body);
    if (!c) return NULL;
    char buf[16] = {0};
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/config/units.txt",
                                     buf, sizeof(buf) - 1);
    bool imperial = n >= 7 && strcmp(buf, "imperial") == 0;
    lv_obj_t *p = card(body, "СИСТЕМА ЕДИНИЦ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Текущая", imperial ? "ИМПЕРСКИЕ" : "МЕТРИЧЕСКИЕ",
             C_WHITE, &c->lbl[0]);
    row_item(p, "Температура", "°C / °F", C_MUTED, &c->lbl[1]);
    row_item(p, "Объём", "мл / fl oz", C_MUTED, &c->lbl[2]);
    row_item(p, "Давление", "бар / psi", C_MUTED, &c->lbl[3]);
    c->status = ui_fut_label(body, "Файл: /sdcard/config/units.txt",
                             &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПЕРЕКЛЮЧИТЬ", on_units_toggle, NULL, 0x2A6E3B);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ---------- сервис ---------- */

static void srv_status_apply(screen_ctx_t *c)
{
    if (!c) return;
    char up[24];
    fmt_uptime((uint32_t)(esp_timer_get_time() / 1000000ULL), up, sizeof(up));
    lv_label_set_text(c->lbl[0], up);
    lv_label_set_text_fmt(c->lbl[1], "%lu КБ",
                          (unsigned long)(esp_get_free_heap_size() / 1024u));
    lv_label_set_text_fmt(c->lbl[2], "%lu КБ",
                          (unsigned long)(esp_get_minimum_free_heap_size() / 1024u));
    lv_label_set_text_fmt(c->lbl[3], "%u", (unsigned)uxTaskGetNumberOfTasks());
    set_lbl(c->lbl[4], hmi_storage_sd_ready() ? "ГОТОВА" : "НЕТ",
            hmi_storage_sd_ready() ? C_GREEN : C_ORANGE);
    set_lbl(c->lbl[5], hmi_data_service_ready() ? "РАБОТАЕТ" : "НЕТ",
            hmi_data_service_ready() ? C_GREEN : C_ORANGE);
}

static void srv_status_tick(lv_timer_t *t)
{
    srv_status_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_sys_srv_status(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "СЕРВИС", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "СОСТОЯНИЕ СИСТЕМЫ", 1);
    lv_obj_set_width(p, LV_PCT(100));
    static const char *names[6] = {
        "Наработка", "Свободный heap", "Минимум heap", "Задач",
        "SD-карта", "HTTP API",
    };
    for (int i = 0; i < 6; i++)
        row_item(p, names[i], "—", C_WHITE, &c->lbl[i]);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    srv_status_apply(c);
    c->timer = lv_timer_create(srv_status_tick, 1000, c);
    return c->scr;
}

#if UI_GEN_HAVE_TSENS
static temperature_sensor_handle_t s_tsens;
static bool s_tsens_ready;
#endif

static void srv_temp_apply(screen_ctx_t *c)
{
    if (!c) return;
#if UI_GEN_HAVE_TSENS
    if (!s_tsens_ready) {
        temperature_sensor_config_t cfg = {
            .range_min = -10,
            .range_max = 85,
        };
        if (temperature_sensor_install(&cfg, &s_tsens) == ESP_OK) {
            temperature_sensor_enable(s_tsens);
            s_tsens_ready = true;
        }
    }
    if (s_tsens_ready) {
        float v = 0;
        if (temperature_sensor_get_celsius(s_tsens, &v) == ESP_OK) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%.1f °C", (double)v);
            lv_label_set_text(c->lbl[0], buf);
            set_lbl(c->lbl[1], "датчик ESP32-S3", C_GREEN);
            return;
        }
    }
#endif
    lv_label_set_text(c->lbl[0], "—");
    set_lbl(c->lbl[1], "внутренний датчик недоступен", C_ORANGE);
}

static void srv_temp_tick(lv_timer_t *t)
{
    srv_temp_apply((screen_ctx_t *)t->user_data);
}

static lv_obj_t *create_sys_srv_temp(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ТЕМПЕРАТУРА ЧИПА", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ВНУТРЕННИЙ ДАТЧИК", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Температура", "—", C_WHITE, &c->lbl[0]);
    lv_obj_set_style_text_font(c->lbl[0], &cyr_24, 0);
    row_item(p, "Источник", "—", C_MUTED, &c->lbl[1]);
    row_item(p, "Частота CPU", "—", C_WHITE, &c->lbl[2]);
    lv_label_set_text_fmt(c->lbl[2], "%d МГц",
                          (int)CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    srv_temp_apply(c);
    c->timer = lv_timer_create(srv_temp_tick, 2000, c);
    return c->scr;
}

static void on_log_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_ctx || !s_ctx->lbl[0]) return;
    set_sel_from_index(s_ctx, i);
    char *buf = (char *)malloc(5000);
    if (!buf) return;
    size_t n = hmi_storage_read_file(s_ctx->sel, buf, 4999);
    buf[n] = '\0';
    const char *tail = n > 3000 ? buf + (n - 3000) : buf;
    lv_label_set_text(s_ctx->lbl[0], n ? tail : "Файл пуст");
    free(buf);
    set_status("%s · %u байт", s_ctx->files[i], (unsigned)n);
}

static lv_obj_t *create_sys_srv_logs(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ЖУРНАЛЫ", &body);
    if (!c) return NULL;
    snprintf(c->dir, sizeof(c->dir), "%s", HMI_SD_MOUNT_POINT "/logs");
    snprintf(c->ext, sizeof(c->ext), "%s", ".csv");
    c->file_cb = on_log_pick;
    c->list = scroll_panel(body);
    lv_obj_set_flex_grow(c->list, 0);
    lv_obj_set_height(c->list, 150);
    files_rebuild(c);
    lv_obj_t *sp = scroll_panel(body);
    lv_obj_t *txt = ui_fut_label(sp, "Выберите файл выше", &cyr_12, C_WHITE);
    lv_obj_set_width(txt, LV_PCT(100));
    lv_label_set_long_mode(txt, LV_LABEL_LONG_WRAP);
    c->lbl[0] = txt;
    c->status = ui_fut_label(body, "", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ОБНОВИТЬ", on_files_refresh, NULL, 0x2A3B4C);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

static void on_reboot_confirm(lv_event_t *e)
{
    (void)e;
    if (!s_ctx) return;
    if (!s_ctx->aux) {
        s_ctx->aux = 1;
        set_status("Повторное нажатие перезагрузит HMI");
        return;
    }
    set_status("Перезагрузка HMI...");
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_restart();
}

static lv_obj_t *create_sys_srv_reboot(ui_gen_screen_t id)
{
    lv_obj_t *body = NULL;
    screen_ctx_t *c = ctx_create(id, "ПЕРЕЗАГРУЗКА", &body);
    if (!c) return NULL;
    lv_obj_t *p = card(body, "ПЕРЕЗАГРУЗКА HMI", 1);
    lv_obj_set_width(p, LV_PCT(100));
    row_item(p, "Текущий раздел",
             esp_ota_get_running_partition()->label, C_WHITE, &c->lbl[0]);
    char up[24];
    fmt_uptime((uint32_t)(esp_timer_get_time() / 1000000ULL), up, sizeof(up));
    row_item(p, "Наработка", up, C_WHITE, &c->lbl[1]);
    c->status = ui_fut_label(body,
        "Перезагрузка прервёт обмен с контроллером", &cyr_14, C_MUTED);
    lv_obj_set_width(c->status, LV_PCT(100));
    lv_obj_t *acts = action_row(body, 44);
    action_btn(acts, "ПЕРЕЗАГРУЗИТЬ", on_reboot_confirm, NULL, 0x8C2A2A);
    action_btn(acts, "НАЗАД", on_back_cb, NULL, 0x2A3B4C);
    return c->scr;
}

/* ======================= обёртки подготовки ======================= */

static lv_obj_t *create_prep_cal_temp(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Т куба", "Уставка", "dT (уставка - куб)", "Мощность",
    };
    return create_prep_measure(id, "КАЛИБРОВКА T", "temp", names, 4, false, 0);
}

static lv_obj_t *create_prep_cal_level(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Уровень", "Переполнение", "Нет потока", "Объёмный гард",
    };
    return create_prep_measure(id, "КАЛИБРОВКА УРОВНЯ", "level", names, 4,
                               false, 1);
}

static lv_obj_t *create_prep_cal_actuators(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Мощность", "Регулятор", "Флуд-гард", "EQ lock",
    };
    return create_prep_measure(id, "КАЛИБРОВКА ПРИВОДОВ", "actuators", names, 4,
                               true, 2);
}

static lv_obj_t *create_prep_check_list(ui_gen_screen_t id)
{
    static const char *names[6] = {
        "Связь CAN", "SD-карта", "E-STOP", "Флуд", "Весы HX711", "ZMPT",
    };
    return create_prep_measure(id, "ЧЕК-ЛИСТ", "checklist", names, 6, false, 3);
}

static lv_obj_t *create_prep_check_valves(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Флуд", "Переполнение", "Нет потока", "Объёмный гард",
    };
    return create_prep_measure(id, "КЛАПАНЫ", "valves", names, 4, false, 4);
}

static lv_obj_t *create_prep_check_seal(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Давление (baro)", "PT506", "XGZP", "ZMPT",
    };
    return create_prep_measure(id, "ГЕРМЕТИЧНОСТЬ", "seal", names, 4, false, 5);
}

static lv_obj_t *create_prep_check_heat(ui_gen_screen_t id)
{
    static const char *names[4] = {
        "Т куба", "Уставка", "Мощность", "Регулятор",
    };
    return create_prep_measure(id, "НАГРЕВ", "heat", names, 4, true, 6);
}

/* ======================= диспетчер ======================= */

lv_obj_t *ui_gen_content_create(ui_gen_screen_t id)
{
    const char *n = ui_gen_id_name(id);
    if (!n) n = "";

    /* Доска режимов — не сетка детей, а карточки со статусом (B5). */
    if (id == UI_GEN_MODES) return create_modes_board(id);
    if (strncmp(n, "mode_", 5) == 0) return create_mode_menu(id);
    /* Настройка режима — один экран с вкладками (B2). */
    if (id == UI_GEN_SETTINGS) return create_settings(id);

    /* Все узлы дерева с детьми — сетка плиток детей. */
    if (ui_gen_child_count(id) > 0) return create_menu(id);

    /* B1: глобальные экраны (режим берётся из состояния). */
    if (id == UI_GEN_CALC_STRENGTH || id == UI_GEN_CALC_TEMP ||
        id == UI_GEN_CALC_FLOW || id == UI_GEN_CALC_UNITS)
        return ui_docs_calc_create(id);
    if (strcmp(n, "params") == 0)       return create_params(id);
    if (strcmp(n, "equipment") == 0)    return create_equipment(id);
    if (strcmp(n, "limits") == 0)       return create_limits(id);
    if (strcmp(n, "alarms") == 0)       return create_alarms(id);
    if (strcmp(n, "journal") == 0)      return create_journal(id);
    if (strcmp(n, "report") == 0)       return create_report(id);
    if (strcmp(n, "recipe_load") == 0)  return create_recipe_load(id);
    if (strcmp(n, "recipe_save") == 0)  return create_recipe_save(id);
    if (strcmp(n, "recipe_io") == 0)    return create_recipe_io(id);

    if (strncmp(n, "dash_", 5) == 0)      return create_dashboard(id);
    if (strncmp(n, "charts_", 7) == 0)    return create_charts(id);
    if (strncmp(n, "journal_", 8) == 0)   return create_journal(id);
    if (strncmp(n, "alarms_", 7) == 0)    return create_alarms(id);
    if (strncmp(n, "report_", 7) == 0)    return create_report(id);
    if (strncmp(n, "params_", 7) == 0)    return create_params(id);
    if (strncmp(n, "equipment_", 10) == 0) return create_equipment(id);
    if (strncmp(n, "limits_", 7) == 0)    return create_limits(id);
    if (strncmp(n, "recipe_load_", 12) == 0) return create_recipe_load(id);
    if (strncmp(n, "recipe_save_", 12) == 0) return create_recipe_save(id);
    if (strncmp(n, "recipe_io_", 10) == 0)   return create_recipe_io(id);

    if (strcmp(n, "prep_import_file") == 0)   return create_prep_import_file(id);
    if (strcmp(n, "prep_import_can") == 0)    return create_prep_import_can(id);
    if (strcmp(n, "prep_import_verify") == 0) return create_prep_import_verify(id);
    if (strcmp(n, "prep_eq_scan") == 0)       return create_prep_eq_scan(id);
    if (strcmp(n, "prep_eq_map") == 0)        return create_prep_eq_map(id);
    if (strcmp(n, "prep_eq_versions") == 0)   return create_prep_eq_versions(id);
    if (strcmp(n, "prep_prof_list") == 0)     return create_prep_profiles(id, 0);
    if (strcmp(n, "prep_prof_new") == 0)      return create_prep_profiles(id, 1);
    if (strcmp(n, "prep_prof_copy") == 0)     return create_prep_profiles(id, 2);
    if (strcmp(n, "prep_prof_delete") == 0)   return create_prep_profiles(id, 3);
    if (strcmp(n, "prep_cal_temp") == 0)      return create_prep_cal_temp(id);
    if (strcmp(n, "prep_cal_level") == 0)     return create_prep_cal_level(id);
    if (strcmp(n, "prep_cal_actuators") == 0) return create_prep_cal_actuators(id);
    if (strcmp(n, "prep_check_list") == 0)    return create_prep_check_list(id);
    if (strcmp(n, "prep_check_valves") == 0)  return create_prep_check_valves(id);
    if (strcmp(n, "prep_check_seal") == 0)    return create_prep_check_seal(id);
    if (strcmp(n, "prep_check_heat") == 0)    return create_prep_check_heat(id);
    if (strcmp(n, "prep_export") == 0)        return create_prep_export(id);

    if (strcmp(n, "diag_equipment") == 0)      return create_diag_equipment(id);
    if (strcmp(n, "diag_test_sensors") == 0)   return create_diag_sensors(id);
    if (strcmp(n, "diag_test_actuators") == 0) return create_equipment(id);
    if (strcmp(n, "diag_test_result") == 0)    return create_diag_test_result(id);
    if (strcmp(n, "diag_journal_events") == 0) return create_diag_journal_events(id);
    if (strcmp(n, "diag_journal_alarms") == 0) return create_diag_journal_alarms(id);
    if (strcmp(n, "diag_journal_can") == 0)    return create_diag_journal_can(id);
    if (strcmp(n, "diag_act_state") == 0)      return create_diag_act_state(id);
    if (strcmp(n, "diag_act_manual") == 0)     return create_diag_actuators(id);
    if (strcmp(n, "diag_act_locks") == 0)      return create_diag_locks(id);
    if (strcmp(n, "diag_ai_status") == 0)      return create_diag_ai_status(id);
    if (strcmp(n, "diag_ai_predict") == 0)     return create_diag_ai_predict(id);
    if (strcmp(n, "diag_ai_log") == 0)         return create_diag_ai_log(id);
    if (strcmp(n, "diag_ai_update") == 0)      return create_diag_ai_update(id);
    if (strcmp(n, "diag_net_can") == 0)        return create_diag_net_can(id);
    if (strcmp(n, "diag_net_wifi") == 0)       return create_diag_net_wifi(id);
    if (strcmp(n, "diag_net_api") == 0)        return create_diag_net_api(id);
    if (strcmp(n, "diag_net_ping") == 0)       return create_diag_net_ping(id);
    if (strcmp(n, "diag_export") == 0)         return create_diag_export(id);

    if (strcmp(n, "sys_ui_theme") == 0)       return create_sys_theme(id);
    if (strcmp(n, "sys_ui_brightness") == 0)  return create_sys_brightness(id);
    if (strcmp(n, "sys_ui_font") == 0)        return create_sys_font(id);
    if (strcmp(n, "sys_ui_input") == 0)       return create_sys_input(id);
    if (strcmp(n, "sys_roles_list") == 0)     return create_sys_roles_list(id);
    if (strcmp(n, "sys_roles_rights") == 0)   return create_sys_roles_rights(id);
    if (strcmp(n, "sys_roles_pin") == 0)      return create_sys_roles_pin(id);
    if (strcmp(n, "sys_roles_permanent") == 0) return create_sys_roles_permanent(id);
    if (strcmp(n, "sys_io_backup") == 0)      return create_sys_io_backup(id);
    if (strcmp(n, "sys_io_restore") == 0)     return create_sys_io_restore(id);
    if (strcmp(n, "sys_io_factory") == 0)     return create_sys_io_factory(id);
    if (strcmp(n, "sys_update_check") == 0)   return create_sys_update_check(id);
    if (strcmp(n, "sys_update_hmi") == 0)     return create_sys_update_hmi(id);
    if (strcmp(n, "sys_update_ctrl") == 0)    return create_sys_update_ctrl(id);
    if (strcmp(n, "sys_update_rollback") == 0) return create_sys_update_rollback(id);
    if (strcmp(n, "sys_api_endpoints") == 0)  return create_sys_api_endpoints(id);
    if (strcmp(n, "sys_api_rate") == 0)       return create_sys_api_rate(id);
    if (strcmp(n, "sys_api_clients") == 0)    return create_sys_api_clients(id);
    if (strcmp(n, "sys_lang_ru") == 0)        return create_sys_lang_ru(id);
    if (strcmp(n, "sys_lang_en") == 0)        return create_sys_lang_en(id);
    if (strcmp(n, "sys_lang_date") == 0)      return create_sys_lang_date(id);
    if (strcmp(n, "sys_lang_units") == 0)     return create_sys_lang_units(id);
    if (strcmp(n, "sys_srv_status") == 0)     return create_sys_srv_status(id);
    if (strcmp(n, "sys_srv_temp") == 0)       return create_sys_srv_temp(id);
    if (strcmp(n, "sys_srv_logs") == 0)       return create_sys_srv_logs(id);
    if (strcmp(n, "sys_srv_reboot") == 0)     return create_sys_srv_reboot(id);

    /* Сюда попадать не должны: все листья покрыты семействами. */
    return create_menu(id);
}
