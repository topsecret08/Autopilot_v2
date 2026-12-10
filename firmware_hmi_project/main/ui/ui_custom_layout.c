/*
 * Рендер пользовательской схемы HMI из /sdcard/layouts/<имя>/layout.json.
 *
 * Слои: image (PNG с SD), sensor, status, button, actuator, text, rect.
 * Значения датчиков обновляются таймером раз в секунду; кнопки отправляют
 * команды в hmi_can_enqueue_cmd(); исполнитель — проверка с подтверждением.
 */

#include "ui_custom_layout.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"

#include "hmi_can.h"
#include "hmi_storage.h"
#include "hmi_telemetry.h"

#include "ui_fonts.h"
#include "ui_gen_content.h"
#include "ui_generated.h"
#include "ui_metrics.h"
#include "ui_nav.h"

static const char *TAG = "ui_custom";

#define CL_MAX_BINDS 64
#define CL_JSON_MAX  (32 * 1024)

typedef struct {
    lv_obj_t *lbl;
    const char *sensor;   /* sensor id */
    const char *fmt;      /* printf format */
    const char *source;   /* status source */
    const char *on_text;
    const char *off_text;
    uint32_t on_color;
    uint32_t off_color;
    int kind;             /* 0 sensor, 1 status */
} cl_bind_t;

typedef struct {
    lv_obj_t *scr;
    cJSON *json;
    lv_timer_t *timer;
    int mode;
    int nbinds;
    cl_bind_t binds[CL_MAX_BINDS];
} cl_ctx_t;

static lv_obj_t *s_confirm;
static int s_cur_mode_hint;
static char s_pending[40];
static lv_obj_t *s_toast;
static lv_timer_t *s_toast_timer;

/* ---------------------------------------------------------------- toast */

static void cl_toast_hide(lv_timer_t *t)
{
    (void)t;
    if (s_toast) { lv_obj_del(s_toast); s_toast = NULL; }
    s_toast_timer = NULL;
}

static void cl_toast(const char *text, bool ok)
{
    if (s_toast) { lv_obj_del(s_toast); s_toast = NULL; }
    if (s_toast_timer) { lv_timer_del(s_toast_timer); s_toast_timer = NULL; }

    s_toast = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_toast, LV_SIZE_CONTENT, 44);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_set_style_bg_color(s_toast,
        lv_color_hex(ok ? UI_HMI_PANEL_BG : UI_HMI_DANGER_BRIGHT), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_toast,
        lv_color_hex(ok ? UI_NEON_BLUE : UI_HMI_DANGER_BRIGHT), 0);
    lv_obj_set_style_border_width(s_toast, 1, 0);
    lv_obj_set_style_radius(s_toast, 12, 0);
    lv_obj_set_style_pad_hor(s_toast, 18, 0);
    lv_obj_set_style_pad_ver(s_toast, 8, 0);
    lv_obj_clear_flag(s_toast, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = lv_label_create(s_toast);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &cyr_14, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(UI_WHITE), 0);
    lv_obj_center(l);

    s_toast_timer = lv_timer_create(cl_toast_hide, 1800, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

/* ---------------------------------------------------------------- helpers */

static const char *cl_str(cJSON *o, const char *key, const char *def)
{
    if (!o) return def;
    cJSON *i = cJSON_GetObjectItemCaseSensitive(o, key);
    return (cJSON_IsString(i) && i->valuestring) ? i->valuestring : def;
}

static int cl_num(cJSON *o, const char *key, int def)
{
    if (!o) return def;
    cJSON *i = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsNumber(i)) return (int)i->valuedouble;
    return def;
}

static double cl_dnum(cJSON *o, const char *key, double def)
{
    if (!o) return def;
    cJSON *i = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsNumber(i)) return i->valuedouble;
    return def;
}

static bool cl_bool(cJSON *o, const char *key, bool def)
{
    if (!o) return def;
    cJSON *i = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsBool(i)) return cJSON_IsTrue(i);
    return def;
}

static uint32_t cl_hex(const char *s, uint32_t def)
{
    if (!s || s[0] != '#') return def;
    char *end = NULL;
    unsigned long v = strtoul(s + 1, &end, 16);
    if (end == s + 1) return def;
    return (uint32_t)(v & 0xFFFFFF);
}

static lv_color_t cl_color(const char *s, uint32_t def)
{
    return lv_color_hex(cl_hex(s, def));
}

static lv_opa_t cl_opa(cJSON *L, const char *key, int def)
{
    int v = cl_num(L, key, def);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return (lv_opa_t)((v * 255) / 100);
}

static lv_coord_t cl_radius(cJSON *L, int def)
{
    const char *shape = cl_str(L, "shape", "");
    if (!strcmp(shape, "rect")) return 0;
    if (!strcmp(shape, "pill") || !strcmp(shape, "circle"))
        return LV_RADIUS_CIRCLE;
    return cl_num(L, "radius", def);
}

static const lv_font_t *cl_font(int px)
{
    if (px <= 12) return &cyr_12;
    if (px <= 14) return &cyr_14;
    if (px <= 16) return &cyr_16;
    if (px <= 18) return &cyr_18;
    if (px <= 20) return &cyr_20;
    if (px <= 24) return &cyr_24;
    if (px <= 28) return &cyr_28;
    return &cyr_32;
}

static void cl_rotate(lv_obj_t *o, int deg)
{
    if (!deg) return;
    while (deg > 180) deg -= 360;
    while (deg < -180) deg += 360;
    lv_obj_set_style_transform_angle(o, (lv_coord_t)(deg * 10), 0);
    lv_obj_set_style_transform_pivot_x(o, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(o, LV_PCT(50), 0);
}

static const char *cl_stage(uint8_t stg)
{
    static const char *n[] = {
        "Ожидание", "Нагрев", "Стабилизация", "Головы", "Тело",
        "Хвосты", "Охлаждение", "Готово", "Проверка", "Разгон",
        "Работа", "Ошибка"
    };
    return stg < 12 ? n[stg] : "?";
}

static void cl_uptime(uint32_t sec, char *out, size_t len)
{
    unsigned h = (sec % 86400u) / 3600u;
    unsigned m = (sec % 3600u) / 60u;
    unsigned s = sec % 60u;
    snprintf(out, len, "%02u:%02u:%02u", h, m, s);
}

static int cl_alarms(const hmi_telemetry_t *tm)
{
    if (!tm) return 0;
    int n = 0;
    if (!tm->link) n++;
    if (tm->estop_active) n++;
    if (tm->flood_active) n++;
    if (tm->overflow_latched || tm->volume_overflow) n++;
    if (tm->eq_lock_active) n++;
    if (tm->volume_guard_active) n++;
    if (tm->volume_no_flow) n++;
    return n;
}

static const char *cl_mode_key(int mode)
{
    static const char *k[9] = {
        "distill", "rectify", "beer", "pvk", "nbk",
        "vacuum", "double", "gabriel", "ferment"
    };
    return (mode >= 0 && mode < 9) ? k[mode] : "distill";
}

static bool cl_layout_file(const char *name, char *path, size_t len)
{
    if (!name || !name[0]) return false;
    snprintf(path, len, HMI_SD_MOUNT_POINT "/layouts/%.*s/layout.json",
             31, name);
    struct stat st;
    return stat(path, &st) == 0;
}

/* Раскладка по умолчанию из /sdcard/layouts/index.json:
 * {"version":1,"modes":{"0":"my_distill", ...}} */
static bool cl_index_name(int mode, char *out, size_t len)
{
    const char *path = HMI_SD_MOUNT_POINT "/layouts/index.json";
    struct stat st;
    if (stat(path, &st) != 0) return false;
    char *buf = malloc(4096);
    if (!buf) return false;
    size_t n = hmi_storage_read_file(path, buf, 4096);
    if (!n) { free(buf); return false; }
    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) return false;
    bool ok = false;
    cJSON *modes = cJSON_GetObjectItemCaseSensitive(root, "modes");
    if (cJSON_IsObject(modes)) {
        char key[8];
        snprintf(key, sizeof(key), "%d", mode);
        cJSON *it = cJSON_GetObjectItemCaseSensitive(modes, key);
        if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
            snprintf(out, len, "%.*s", (int)len - 1, it->valuestring);
            ok = true;
        }
    }
    cJSON_Delete(root);
    return ok;
}

int ui_custom_layout_list(char names[][64], int max)
{
    if (!hmi_storage_sd_ready() || !names || max <= 0) return 0;
    char raw[32][64];
    int n = hmi_storage_list_dir(HMI_SD_MOUNT_POINT "/layouts", raw, 32);
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (raw[i][0] == '.') continue;
        char p[160];
        if (!cl_layout_file(raw[i], p, sizeof(p))) continue;
        snprintf(names[k], 64, "%.*s", 63, raw[i]);
        k++;
    }
    return k;
}

bool ui_custom_layout_name(int mode, char *out, size_t len)
{
    if (!out || len < 2) return false;
    out[0] = '\0';
    if (!hmi_storage_sd_ready()) return false;

    nvs_handle_t h;
    esp_err_t e = ESP_FAIL;
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        char key[16];
        snprintf(key, sizeof(key), "screen_%d", mode);
        size_t l = len;
        e = nvs_get_str(h, key, out, &l);
        nvs_close(h);
    }
    if (e != ESP_OK || !out[0]) {
        /* Явного выбора нет — берём раскладку из index.json (её пишет
         * конструктор при «Сохранить всё»). */
        if (!cl_index_name(mode, out, len)) { out[0] = '\0'; return false; }
    }

    char p[160];
    if (!cl_layout_file(out, p, sizeof(p))) { out[0] = '\0'; return false; }
    return true;
}

int ui_custom_layout_start_mode(void)
{
    uint8_t mode = 0;
    nvs_handle_t h;
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "mode", &mode);
        nvs_close(h);
    }
    char name[40];
    if (ui_custom_layout_name(mode, name, sizeof(name))) return (int)mode;
    return -1;
}

/* ---------------------------------------------------------------- update */

static void cl_sensor_text(const char *id, const char *fmt,
                           const hmi_telemetry_t *tm, char *out, size_t n)
{
    if (!fmt || !fmt[0]) fmt = "%s";
    if (!id) { snprintf(out, n, "—"); return; }
    if (!tm) tm = hmi_telemetry_get();

    if (!strcmp(id, "tc")) snprintf(out, n, fmt, (double)tm->tc);
    else if (!strcmp(id, "ts")) snprintf(out, n, fmt, (double)tm->ts);
    else if (!strcmp(id, "m")) snprintf(out, n, fmt, (double)tm->m);
    else if (!strcmp(id, "p")) snprintf(out, n, fmt, (double)tm->p);
    else if (!strcmp(id, "lv")) snprintf(out, n, fmt, (unsigned)tm->lv);
    else if (!strcmp(id, "flow")) snprintf(out, n, fmt, (double)tm->flow);
    else if (!strcmp(id, "baro")) snprintf(out, n, fmt, (double)tm->baro * 1000.0);
    else if (!strcmp(id, "pt506_bar")) snprintf(out, n, fmt, (double)tm->pt506_bar);
    else if (!strcmp(id, "heads")) snprintf(out, n, fmt, (unsigned long)tm->heads);
    else if (!strcmp(id, "body")) snprintf(out, n, fmt, (unsigned long)tm->body);
    else if (!strcmp(id, "tails")) snprintf(out, n, fmt, (unsigned long)tm->tails);
    else if (!strcmp(id, "alarm_count")) snprintf(out, n, fmt, (unsigned)cl_alarms(tm));
    else if (!strcmp(id, "stg")) snprintf(out, n, fmt, cl_stage(tm->stg));
    else if (!strcmp(id, "frac")) snprintf(out, n, fmt, tm->frac[0] ? tm->frac : "—");
    else if (!strcmp(id, "elapsed")) {
        char up[16];
        cl_uptime(tm->elapsed, up, sizeof(up));
        snprintf(out, n, fmt, up);
    } else {
        snprintf(out, n, "—");
    }
}

static bool cl_status_on(const char *src, const hmi_telemetry_t *tm)
{
    if (!src || !tm) return false;
    if (!strcmp(src, "link")) return tm->link;
    if (!strcmp(src, "run")) return tm->run && !tm->pause;
    if (!strcmp(src, "pause")) return tm->pause;
    if (!strcmp(src, "estop")) return tm->estop_active;
    if (!strcmp(src, "alarm_count")) return cl_alarms(tm) > 0;
    return false;
}

static void cl_replace_braces(char *out, size_t n, const char *src, int value)
{
    const char *p = strstr(src, "{}");
    if (!p) { snprintf(out, n, "%s", src); return; }
    snprintf(out, n, "%.*s%d%s", (int)(p - src), src, value, p + 2);
}

static void cl_update(cl_ctx_t *ctx)
{
    if (!ctx) return;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    for (int i = 0; i < ctx->nbinds; i++) {
        cl_bind_t *b = &ctx->binds[i];
        if (!b->lbl) continue;
        char buf[96];
        if (b->kind == 0) {
            cl_sensor_text(b->sensor, b->fmt, tm, buf, sizeof(buf));
        } else {
            bool on = cl_status_on(b->source, tm);
            const char *txt = on ? (b->on_text ? b->on_text : "ВКЛ")
                                 : (b->off_text ? b->off_text : "ВЫКЛ");
            if (!strcmp(b->source, "alarm_count") && on)
                cl_replace_braces(buf, sizeof(buf), txt, cl_alarms(tm));
            else
                snprintf(buf, sizeof(buf), "%s", txt);
            lv_color_t c = lv_color_hex(on ? b->on_color : b->off_color);
            if (lv_color_to32(lv_obj_get_style_text_color(b->lbl, 0)) !=
                lv_color_to32(c))
                lv_obj_set_style_text_color(b->lbl, c, 0);
        }
        if (strcmp(lv_label_get_text(b->lbl), buf) != 0)
            lv_label_set_text(b->lbl, buf);
    }
}

static void cl_tick(lv_timer_t *t)
{
    cl_update((cl_ctx_t *)t->user_data);
}

/* --------------------------------------------------------------- actions */

static void cl_confirm_close(void)
{
    if (s_confirm) { lv_obj_del(s_confirm); s_confirm = NULL; }
}

static void cl_confirm_cancel(lv_event_t *e)
{
    (void)e;
    cl_confirm_close();
}

static void cl_confirm_ok(lv_event_t *e)
{
    int ch = (int)(intptr_t)lv_event_get_user_data(e);
    char cmd[96];
    snprintf(cmd, sizeof(cmd),
             "{\"cmd\":\"actuator_test\",\"channel\":%d,\"ms\":3000}", ch);
    if (hmi_can_enqueue_cmd(cmd) == ESP_OK)
        cl_toast("Тест канала запущен (3 с)", true);
    else
        cl_toast("CAN занят — тест не отправлен", false);
    cl_confirm_close();
}

static void cl_actuator_confirm(int ch, const char *name)
{
    cl_confirm_close();
    lv_obj_t *top = lv_layer_top();
    s_confirm = lv_obj_create(top);
    lv_obj_set_size(s_confirm, 460, 196);
    lv_obj_center(s_confirm);
    lv_obj_set_style_bg_color(s_confirm, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(s_confirm, lv_color_hex(UI_NEON_BLUE), 0);
    lv_obj_set_style_border_width(s_confirm, 2, 0);
    lv_obj_set_style_radius(s_confirm, 14, 0);
    lv_obj_set_style_pad_all(s_confirm, 14, 0);
    lv_obj_set_style_pad_gap(s_confirm, 10, 0);
    lv_obj_clear_flag(s_confirm, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_confirm, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_confirm, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *t = lv_label_create(s_confirm);
    lv_label_set_text(t, "ПРОВЕРКА ИСПОЛНИТЕЛЯ");
    lv_obj_set_style_text_font(t, &cyr_18, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_NEON_CYAN), 0);
    lv_obj_t *n = lv_label_create(s_confirm);
    lv_label_set_text(n, name && name[0] ? name : "канал");
    lv_obj_set_style_text_font(n, &cyr_16, 0);
    lv_obj_set_style_text_color(n, lv_color_hex(UI_WHITE), 0);
    lv_obj_t *t2 = lv_label_create(s_confirm);
    lv_label_set_text(t2, "Тест 3 секунды. Убедитесь, что это безопасно.");
    lv_obj_set_style_text_font(t2, &cyr_12, 0);
    lv_obj_set_style_text_color(t2, lv_color_hex(UI_MUTED_BLUE), 0);

    lv_obj_t *row = lv_obj_create(s_confirm);
    lv_obj_set_size(row, LV_PCT(100), 48);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 10, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *no = lv_btn_create(row);
    lv_obj_set_flex_grow(no, 1);
    lv_obj_set_height(no, 44);
    lv_obj_set_style_bg_color(no, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(no, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_border_width(no, 1, 0);
    lv_obj_add_event_cb(no, cl_confirm_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *nl = lv_label_create(no);
    lv_label_set_text(nl, "ОТМЕНА");
    lv_obj_set_style_text_font(nl, &cyr_14, 0);
    lv_obj_center(nl);

    lv_obj_t *yes = lv_btn_create(row);
    lv_obj_set_flex_grow(yes, 1);
    lv_obj_set_height(yes, 44);
    lv_obj_set_style_bg_color(yes, lv_color_hex(UI_NEON_BLUE), 0);
    lv_obj_add_event_cb(yes, cl_confirm_ok, LV_EVENT_CLICKED,
                        (void *)(intptr_t)ch);
    lv_obj_t *yl = lv_label_create(yes);
    lv_label_set_text(yl, "ТЕСТ");
    lv_obj_set_style_text_font(yl, &cyr_14, 0);
    lv_obj_center(yl);
}

static void cl_actuator_cb(lv_event_t *e)
{
    cJSON *L = (cJSON *)lv_event_get_user_data(e);
    int ch = cl_num(L, "channel", 0);
    const char *name = cl_str(L, "name", "");
    if (cl_bool(L, "confirm", true)) {
        cl_actuator_confirm(ch, name);
    } else {
        char cmd[96];
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"actuator_test\",\"channel\":%d,\"ms\":3000}", ch);
        hmi_can_enqueue_cmd(cmd);
    }
}

static void cl_button_cb(lv_event_t *e)
{
    cJSON *L = (cJSON *)lv_event_get_user_data(e);
    if (!L) return;
    const char *act = cl_str(L, "action", "");
    int mode = cl_num(L, "mode", -1);

    if (!strcmp(act, "start")) {
        char cmd[96];
        const char *key = cl_mode_key(mode >= 0 ? mode : s_cur_mode_hint);
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"start\",\"mode\":\"%s\"}", key);
        bool ok = hmi_can_enqueue_cmd(cmd) == ESP_OK;
        cl_toast(ok ? "Пуск отправлен" : "CAN занят", ok);
    } else if (!strcmp(act, "stop")) {
        bool ok = hmi_can_enqueue_cmd("{\"cmd\":\"stop\"}") == ESP_OK;
        cl_toast(ok ? "Стоп отправлен" : "CAN занят", ok);
    } else if (!strcmp(act, "power")) {
        char cmd[64];
        int v = cl_num(L, "value", 0);
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"power\",\"value\":%d}", v);
        bool ok = hmi_can_enqueue_cmd(cmd) == ESP_OK;
        char msg[48];
        snprintf(msg, sizeof(msg), "Мощность %d%%", v);
        cl_toast(ok ? msg : "CAN занят", ok);
    } else if (!strcmp(act, "setpoint")) {
        char cmd[128];
        int m = mode >= 0 ? mode : s_cur_mode_hint;
        int field = cl_num(L, "field", 0);
        double value = cl_dnum(L, "value", 0.0);
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,\"value\":%.3f}",
                 m, field, value);
        bool ok = hmi_can_enqueue_cmd(cmd) == ESP_OK;
        char msg[64];
        snprintf(msg, sizeof(msg), "Уставка: %.3g", value);
        cl_toast(ok ? msg : "CAN занят", ok);
    } else if (!strcmp(act, "mode")) {
        if (mode >= 0) ui_state_mode_select(mode);
    } else if (!strcmp(act, "screen")) {
        const char *target = cl_str(L, "target", "");
        if (!strncmp(target, "gen:", 4)) {
            int id = ui_gen_find(target + 4);
            if (id >= 0)
                ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)id });
        } else if (!strncmp(target, "layout:", 7)) {
            ui_custom_layout_open(target + 7, s_cur_mode_hint);
        } else if (target[0]) {
            ui_custom_layout_open(target, s_cur_mode_hint);
        }
    }
}

/* ---------------------------------------------------------------- build */

static lv_obj_t *cl_layer(lv_obj_t *scr, cJSON *L)
{
    int x = cl_num(L, "x", 0), y = cl_num(L, "y", 0);
    int w = cl_num(L, "w", 100), h = cl_num(L, "h", 40);
    if (w < 2) w = 2;
    if (h < 2) h = 2;

    lv_obj_t *o = lv_obj_create(scr);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    int op = cl_num(L, "opacity", 100);
    if (op < 100) lv_obj_set_style_opa(o, (lv_opa_t)((op * 255) / 100), 0);
    cl_rotate(o, cl_num(L, "rot", 0));
    return o;
}

static lv_obj_t *cl_text_in(lv_obj_t *parent, const char *txt,
                            const lv_font_t *font, lv_color_t color,
                            const char *align, int dy)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt ? txt : "");
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l,
        align && !strcmp(align, "left") ? LV_TEXT_ALIGN_LEFT :
        align && !strcmp(align, "right") ? LV_TEXT_ALIGN_RIGHT :
                                           LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, dy);
    return l;
}

static void cl_back_cb(lv_event_t *e)
{
    (void)e;
    ui_nav_back();
}

static void cl_delete_cb(lv_event_t *e)
{
    cl_ctx_t *ctx = (cl_ctx_t *)lv_event_get_user_data(e);
    if (!ctx) return;
    cl_confirm_close();
    if (ctx->timer) { lv_timer_del(ctx->timer); ctx->timer = NULL; }
    if (ctx->json) { cJSON_Delete(ctx->json); ctx->json = NULL; }
    free(ctx);
}

lv_obj_t *ui_custom_layout_create_named(const char *name, int mode)
{
    char path[160];
    if (!cl_layout_file(name, path, sizeof(path))) {
        ESP_LOGW(TAG, "layout '%s' not found", name ? name : "");
        return NULL;
    }

    char *buf = heap_caps_malloc(CL_JSON_MAX, MALLOC_CAP_SPIRAM);
    if (!buf) buf = malloc(CL_JSON_MAX);
    if (!buf) return NULL;
    size_t n = hmi_storage_read_file(path, buf, CL_JSON_MAX);
    if (!n) { free(buf); return NULL; }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        ESP_LOGW(TAG, "layout '%s': JSON parse failed", name);
        return NULL;
    }

    cl_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) { cJSON_Delete(root); return NULL; }
    ctx->json = root;
    ctx->mode = mode;
    s_cur_mode_hint = mode;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, 800, 480);
    cJSON *canvas = cJSON_GetObjectItemCaseSensitive(root, "canvas");
    lv_obj_set_style_bg_color(scr, cl_color(cl_str(canvas, "bg", "#0B1118"),
                                            UI_HMI_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
    ctx->scr = scr;

    cJSON *layers = cJSON_GetObjectItemCaseSensitive(root, "layers");
    int cnt = cJSON_IsArray(layers) ? cJSON_GetArraySize(layers) : 0;
    for (int i = 0; i < cnt; i++) {
        cJSON *L = cJSON_GetArrayItem(layers, i);
        if (!cJSON_IsObject(L)) continue;
        const char *type = cl_str(L, "type", "");
        lv_obj_t *o = cl_layer(scr, L);

        if (!strcmp(type, "image")) {
            const char *asset = cl_str(L, "asset", "");
            if (asset[0]) {
                char full[220];
                snprintf(full, sizeof(full),
                         HMI_SD_MOUNT_POINT "/layouts/%.*s/%.*s",
                         31, name, 63, asset);
                struct stat st;
                if (stat(full, &st) == 0) {
                    char src[220];
                    snprintf(src, sizeof(src), "S:/layouts/%.*s/%.*s",
                             31, name, 63, asset);
                    lv_obj_t *img = lv_img_create(o);
                    lv_img_set_src(img, src);
                    lv_obj_set_size(img, LV_PCT(100), LV_PCT(100));
                    lv_obj_center(img);
                } else {
                    ESP_LOGW(TAG, "asset missing: %s", full);
                    lv_obj_t *m = lv_label_create(o);
                    lv_label_set_text_fmt(m, "нет файла\n%s", asset);
                    lv_obj_set_style_text_font(m, &cyr_12, 0);
                    lv_obj_set_style_text_color(m,
                        lv_color_hex(UI_HMI_DANGER_BRIGHT), 0);
                    lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0);
                    lv_obj_center(m);
                }
            }
        } else if (!strcmp(type, "sensor")) {
            const char *sid = cl_str(L, "sensor", "tc");
            const char *fmt = cl_str(L, "format", "%.1f °C");
            const char *cap = cl_str(L, "label", "");
            int cap_h = cap[0] ? 16 : 0;
            if (cap[0]) {
                lv_obj_t *c = lv_label_create(o);
                lv_label_set_text(c, cap);
                lv_obj_set_style_text_font(c, &cyr_12, 0);
                lv_obj_set_style_text_color(c, lv_color_hex(UI_MUTED_BLUE), 0);
                lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_width(c, LV_PCT(100));
                lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 0);
            }
            lv_obj_t *l = cl_text_in(o, "—", cl_font(cl_num(L, "font", 24)),
                                     cl_color(cl_str(L, "color", "#FFFFFF"), UI_WHITE),
                                     cl_str(L, "align", "center"), cap_h / 2);
            lv_obj_set_style_text_opa(l, cl_opa(L, "text_opacity", 100), 0);
            if (ctx->nbinds < CL_MAX_BINDS) {
                cl_bind_t *b = &ctx->binds[ctx->nbinds++];
                b->lbl = l; b->sensor = sid; b->fmt = fmt; b->kind = 0;
            }
        } else if (!strcmp(type, "status")) {
            const char *src = cl_str(L, "source", "link");
            lv_obj_t *l = cl_text_in(o, "—", cl_font(cl_num(L, "font", 14)),
                                     cl_color(cl_str(L, "on_color", "#22C55E"),
                                              UI_BRIGHT_GREEN),
                                     cl_str(L, "align", "center"), 0);
            lv_obj_set_style_text_opa(l, cl_opa(L, "text_opacity", 100), 0);
            if (ctx->nbinds < CL_MAX_BINDS) {
                cl_bind_t *b = &ctx->binds[ctx->nbinds++];
                b->lbl = l; b->kind = 1; b->source = src;
                b->on_text = cl_str(L, "on_text", "ВКЛ");
                b->off_text = cl_str(L, "off_text", "ВЫКЛ");
                b->on_color = cl_hex(cl_str(L, "on_color", "#22C55E"), 0x22C55E);
                b->off_color = cl_hex(cl_str(L, "off_color", "#F97316"), 0xF97316);
            }
        } else if (!strcmp(type, "button") || !strcmp(type, "actuator")) {
            lv_obj_t *b = lv_btn_create(o);
            lv_obj_set_size(b, LV_PCT(100), LV_PCT(100));
            lv_obj_set_style_bg_color(b, cl_color(cl_str(L, "color", "#1E90FF"),
                                                  UI_NEON_BLUE), 0);
            lv_obj_set_style_bg_opa(b, cl_opa(L, "bg_opacity", 100), 0);
            lv_obj_set_style_radius(b, cl_radius(L, 12), 0);
            lv_obj_set_style_shadow_width(b, 0, 0);
            const char *txt = cl_str(L, "text",
                                     !strcmp(type, "actuator") ? cl_str(L, "name", "ТЕСТ")
                                                               : "КНОПКА");
            lv_color_t tcol = cl_color(cl_str(L, "text_color", "#FFFFFF"), UI_WHITE);
            lv_obj_t *l = lv_label_create(b);
            lv_label_set_text(l, txt);
            lv_obj_set_style_text_font(l, cl_font(cl_num(L, "font", 18)), 0);
            lv_obj_set_style_text_color(l, tcol, 0);
            lv_obj_set_style_text_opa(l, cl_opa(L, "text_opacity", 100), 0);

            const char *bk = cl_str(L, "bind_kind", "");
            if (bk[0]) {
                /* Кнопка-индикатор: подпись сверху, значение снизу. */
                lv_obj_set_style_text_font(l, &cyr_12, 0);
                lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 3);
                lv_obj_t *v = lv_label_create(b);
                lv_obj_set_style_text_font(v, cl_font(cl_num(L, "font", 18)), 0);
                lv_obj_set_style_text_color(v, tcol, 0);
                lv_obj_set_style_text_opa(v, cl_opa(L, "text_opacity", 100), 0);
                lv_obj_align(v, LV_ALIGN_CENTER, 0, 9);
                if (ctx->nbinds < CL_MAX_BINDS) {
                    cl_bind_t *bd = &ctx->binds[ctx->nbinds++];
                    bd->lbl = v;
                    if (!strcmp(bk, "status")) {
                        bd->kind = 1;
                        bd->source = cl_str(L, "bind_id", "link");
                        bd->on_text = cl_str(L, "bind_on", "ВКЛ");
                        bd->off_text = cl_str(L, "bind_off", "ВЫКЛ");
                        bd->on_color = cl_hex(cl_str(L, "bind_on_color", "#22C55E"),
                                              0x22C55E);
                        bd->off_color = cl_hex(cl_str(L, "bind_off_color", "#F97316"),
                                               0xF97316);
                    } else {
                        bd->kind = 0;
                        bd->sensor = cl_str(L, "bind_id", "tc");
                        bd->fmt = cl_str(L, "bind_format", "%.1f");
                    }
                }
            } else {
                lv_obj_center(l);
            }
            if (!strcmp(type, "actuator"))
                lv_obj_add_event_cb(b, cl_actuator_cb, LV_EVENT_CLICKED, L);
            else
                lv_obj_add_event_cb(b, cl_button_cb, LV_EVENT_CLICKED, L);
        } else if (!strcmp(type, "text")) {
            lv_obj_t *l = cl_text_in(o, cl_str(L, "text", ""), cl_font(cl_num(L, "font", 16)),
                                     cl_color(cl_str(L, "color", "#E6EEF8"), UI_WHITE),
                                     cl_str(L, "align", "left"), 0);
            lv_obj_set_style_text_opa(l, cl_opa(L, "text_opacity", 100), 0);
        } else if (!strcmp(type, "rect")) {
            lv_obj_set_style_bg_color(o, cl_color(cl_str(L, "color", "#121D2A"),
                                                  UI_HMI_PANEL_BG), 0);
            lv_obj_set_style_bg_opa(o, cl_opa(L, "bg_opacity", 100), 0);
            lv_obj_set_style_radius(o, cl_radius(L, 0), 0);
        }
    }

    /* Кнопка «назад» поверх схемы. В макете её нет, поэтому она полупрозрачная
     * и занимает только левый верхний угол. */
    lv_obj_t *back = lv_btn_create(scr);
    lv_obj_set_size(back, 44, 32);
    lv_obj_set_pos(back, 6, 6);
    lv_obj_set_style_bg_color(back, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_70, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_radius(back, 10, 0);
    lv_obj_add_event_cb(back, cl_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(bl, lv_color_hex(UI_WHITE), 0);
    lv_obj_center(bl);

    lv_obj_add_event_cb(scr, cl_delete_cb, LV_EVENT_DELETE, ctx);

    cl_update(ctx);
    ctx->timer = lv_timer_create(cl_tick, 1000, ctx);

    lv_scr_load(scr);
    return scr;
}

lv_obj_t *ui_custom_layout_create(int mode)
{
    char name[40];
    if (!ui_custom_layout_name(mode, name, sizeof(name))) return NULL;
    return ui_custom_layout_create_named(name, mode);
}

void ui_custom_layout_open(const char *name, int mode)
{
    if (!name || !name[0]) return;
    snprintf(s_pending, sizeof(s_pending), "%s", name);
    ui_nav_show((ui_target_t){ UI_TARGET_CUSTOM, 0xFEu });
    (void)mode;
}

const char *ui_custom_layout_pending(void)
{
    return s_pending;
}

void ui_custom_layout_delete_popup(void)
{
    cl_confirm_close();
}
