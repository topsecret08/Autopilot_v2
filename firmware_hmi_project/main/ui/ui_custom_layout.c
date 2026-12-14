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

#define CL_MAX_BINDS 72
#define CL_MAX_VIS   64
#define CL_MAX_CHARTS 8
#define CL_MAX_MARKS  6
#define CL_JSON_MAX  (32 * 1024)

typedef struct {
    lv_obj_t *lbl;
    lv_obj_t *bar;
    lv_obj_t *chart;
    lv_obj_t *obj;
    lv_chart_series_t *series;
    const char *sensor;   /* sensor id */
    const char *fmt;      /* printf format */
    const char *source;   /* status source */
    const char *on_text;
    const char *off_text;
    uint32_t on_color;
    uint32_t off_color;
    uint32_t base_color;
    uint32_t warn_color;
    uint32_t alarm_color;
    double warn_above;
    double alarm_above;
    double warn_below;
    double alarm_below;
    int kind;             /* 0 sensor, 1 status, 2 bar, 3 chart, 4 alarm */
    int min;
    int max;
    int points;
} cl_bind_t;

typedef struct {
    lv_obj_t *obj;
    const char *kind;     /* "status" | "sensor" */
    const char *id;
    int op;               /* 0 >, 1 <, 2 >=, 3 <= */
    double value;
    bool on;
} cl_vis_t;

typedef struct {
    lv_obj_t *line;
    lv_obj_t *lbl;
    int x;
} cl_mark_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *chart;
    int points;
    int width;
    int top;
    int last_stg;
    int nmark;
    uint32_t color;
    cl_mark_t marks[CL_MAX_MARKS];
} cl_chart_t;

typedef struct {
    lv_obj_t *scr;
    cJSON *json;
    lv_timer_t *timer;
    int mode;
    int nbinds;
    cl_bind_t binds[CL_MAX_BINDS];
    int nvis;
    cl_vis_t vis[CL_MAX_VIS];
    int ncharts;
    cl_chart_t charts[CL_MAX_CHARTS];
} cl_ctx_t;

static lv_obj_t *s_confirm;
static int s_cur_mode_hint;
static char s_pending[40];
static lv_obj_t *s_toast;
static lv_timer_t *s_toast_timer;
static int s_pending_channel = -1, s_pending_ms;
static char s_pending_cmd[192];
static char s_pending_msg[96];
static lv_obj_t *s_input;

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

static const char *cl_stage_short(uint8_t stg)
{
    static const char *n[] = {
        "ожид", "нагр", "стаб", "головы", "тело", "хвосты",
        "охл", "готово", "пров", "разгон", "работа", "ошибка"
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

/* Числовое значение датчика для шкал, графиков и условий. */
static double cl_sensor_num(const char *id, const hmi_telemetry_t *tm, bool *ok)
{
    if (!tm) tm = hmi_telemetry_get();
    *ok = true;
    if (!id) { *ok = false; return 0; }
    if (!strcmp(id, "tc")) return (double)tm->tc;
    if (!strcmp(id, "ts")) return (double)tm->ts;
    if (!strcmp(id, "m")) return (double)tm->m;
    if (!strcmp(id, "p")) return (double)tm->p;
    if (!strcmp(id, "lv")) return (double)tm->lv;
    if (!strcmp(id, "flow")) return (double)tm->flow;
    if (!strcmp(id, "baro")) return (double)tm->baro * 1000.0;
    if (!strcmp(id, "pt506_bar")) return (double)tm->pt506_bar;
    if (!strcmp(id, "heads")) return (double)tm->heads;
    if (!strcmp(id, "body")) return (double)tm->body;
    if (!strcmp(id, "tails")) return (double)tm->tails;
    if (!strcmp(id, "alarm_count")) return (double)cl_alarms(tm);
    if (!strcmp(id, "stg")) return (double)tm->stg;
    if (!strcmp(id, "elapsed")) return (double)tm->elapsed;
    if (!strcmp(id, "frac")) {
        if (!strcmp(tm->frac, "heads")) return 1;
        if (!strcmp(tm->frac, "body")) return 2;
        if (!strcmp(tm->frac, "tails")) return 3;
        return 0;
    }
    *ok = false;
    return 0;
}

static uint32_t cl_thr_color(const cl_bind_t *b, double v)
{
    if (isfinite(b->alarm_above) && v >= b->alarm_above) return b->alarm_color;
    if (isfinite(b->warn_above) && v >= b->warn_above) return b->warn_color;
    if (isfinite(b->alarm_below) && v <= b->alarm_below) return b->alarm_color;
    if (isfinite(b->warn_below) && v <= b->warn_below) return b->warn_color;
    return b->base_color;
}

static void cl_bind_thresholds(cl_bind_t *b, cJSON *L, uint32_t def)
{
    b->base_color = cl_hex(cl_str(L, "color", "#FFFFFF"), def);
    b->warn_color = cl_hex(cl_str(L, "warn_color", "#F59E0B"), 0xF59E0B);
    b->alarm_color = cl_hex(cl_str(L, "alarm_color", "#EF4444"), 0xEF4444);
    b->warn_above = cl_dnum(L, "warn_above", NAN);
    b->alarm_above = cl_dnum(L, "alarm_above", NAN);
    b->warn_below = cl_dnum(L, "warn_below", NAN);
    b->alarm_below = cl_dnum(L, "alarm_below", NAN);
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

static void cl_chart_del_mark(cl_chart_t *c, int i)
{
    if (!c || i < 0 || i >= c->nmark) return;
    if (c->marks[i].line) lv_obj_del(c->marks[i].line);
    if (c->marks[i].lbl) lv_obj_del(c->marks[i].lbl);
    for (int k = i; k + 1 < c->nmark; k++)
        c->marks[k] = c->marks[k + 1];
    c->nmark--;
}

static void cl_chart_add_mark(cl_chart_t *c, uint8_t stg)
{
    if (!c || !c->root) return;
    if (c->nmark >= CL_MAX_MARKS) cl_chart_del_mark(c, 0);

    lv_obj_t *line = lv_obj_create(c->root);
    lv_obj_set_size(line, 1, LV_PCT(100));
    lv_obj_set_pos(line, c->width - 2, 0);
    lv_obj_set_style_bg_color(line, lv_color_hex(c->color), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_70, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_radius(line, 0, 0);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_clear_flag(line, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *lbl = lv_label_create(c->root);
    lv_label_set_text(lbl, cl_stage_short(stg));
    lv_obj_set_style_text_font(lbl, &cyr_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(c->color), 0);
    lv_obj_set_pos(lbl, c->width > 34 ? c->width - 30 : 0, c->top + 1);

    c->marks[c->nmark].line = line;
    c->marks[c->nmark].lbl = lbl;
    c->marks[c->nmark].x = c->width - 2;
    c->nmark++;
    c->last_stg = stg;
}

static void cl_chart_tick(cl_chart_t *c, uint8_t stg)
{
    if (!c || !c->root) return;
    if (c->last_stg < 0 || (uint8_t)c->last_stg != stg)
        cl_chart_add_mark(c, stg);

    int step = c->width / (c->points > 0 ? c->points : 60);
    if (step < 1) step = 1;
    for (int i = c->nmark - 1; i >= 0; i--) {
        c->marks[i].x -= step;
        if (c->marks[i].x < -48) {
            cl_chart_del_mark(c, i);
            continue;
        }
        if (c->marks[i].line)
            lv_obj_set_x(c->marks[i].line, c->marks[i].x);
        if (c->marks[i].lbl)
            lv_obj_set_x(c->marks[i].lbl,
                         c->marks[i].x > 30 ? c->marks[i].x - 28 : 0);
    }
}

static bool cl_vis_ok(const cl_vis_t *v, const hmi_telemetry_t *tm)
{
    if (!v || !v->kind) return true;
    if (!strcmp(v->kind, "status"))
        return cl_status_on(v->id, tm) == v->on;
    bool ok = false;
    double n = cl_sensor_num(v->id, tm, &ok);
    if (!ok) return true;
    if (v->op == 0) return n > v->value;
    if (v->op == 1) return n < v->value;
    if (v->op == 2) return n >= v->value;
    if (v->op == 3) return n <= v->value;
    return true;
}

static void cl_update(cl_ctx_t *ctx)
{
    if (!ctx) return;
    const hmi_telemetry_t *tm = hmi_telemetry_get();
    for (int i = 0; i < ctx->nbinds; i++) {
        cl_bind_t *b = &ctx->binds[i];
        char buf[96];
        if (b->kind == 4) {
            int n = cl_alarms(tm);
            bool on = n > 0;
            const char *src = on ? b->on_text : b->off_text;
            if (!src) src = on ? "АВАРИИ: {}" : "Норма";
            if (on) cl_replace_braces(buf, sizeof(buf), src, n);
            else snprintf(buf, sizeof(buf), "%s", src);
            if (b->lbl && strcmp(lv_label_get_text(b->lbl), buf) != 0)
                lv_label_set_text(b->lbl, buf);
            if (b->obj) {
                uint32_t c = on ? b->on_color : b->off_color;
                if (lv_color_to32(lv_obj_get_style_bg_color(b->obj, 0)) != c)
                    lv_obj_set_style_bg_color(b->obj, lv_color_hex(c), 0);
            }
            continue;
        }
        bool ok = false;
        double num = cl_sensor_num(b->sensor, tm, &ok);
        if (b->kind == 0 || b->kind == 2) {
            if (!b->lbl && b->kind == 0) continue;
            if (b->kind == 0) {
                cl_sensor_text(b->sensor, b->fmt, tm, buf, sizeof(buf));
            } else {
                cl_sensor_text(b->sensor, b->fmt, tm, buf, sizeof(buf));
                if (b->bar && ok) {
                    int v = (int)lround(num);
                    if (v < b->min) v = b->min;
                    if (v > b->max) v = b->max;
                    if (lv_bar_get_value(b->bar) != v)
                        lv_bar_set_value(b->bar, v, LV_ANIM_OFF);
                    uint32_t c = cl_thr_color(b, num);
                    if (lv_color_to32(lv_obj_get_style_bg_color(b->bar,
                            LV_PART_INDICATOR)) != c)
                        lv_obj_set_style_bg_color(b->bar, lv_color_hex(c),
                                                  LV_PART_INDICATOR);
                }
            }
            if (b->lbl) {
                if (strcmp(lv_label_get_text(b->lbl), buf) != 0)
                    lv_label_set_text(b->lbl, buf);
                if (ok) {
                    uint32_t c = cl_thr_color(b, num);
                    if (lv_color_to32(lv_obj_get_style_text_color(b->lbl, 0)) != c)
                        lv_obj_set_style_text_color(b->lbl, lv_color_hex(c), 0);
                }
            }
        } else if (b->kind == 1) {
            if (!b->lbl) continue;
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
            if (strcmp(lv_label_get_text(b->lbl), buf) != 0)
                lv_label_set_text(b->lbl, buf);
        } else if (b->kind == 3) {
            if (!b->chart || !b->series || !ok) continue;
            int v = (int)lround(num);
            if (v < b->min) v = b->min;
            if (v > b->max) v = b->max;
            lv_chart_set_next_value(b->chart, b->series, v);
        }
    }

    for (int i = 0; i < ctx->ncharts; i++)
        cl_chart_tick(&ctx->charts[i], tm->stg);

    for (int i = 0; i < ctx->nvis; i++) {
        cl_vis_t *v = &ctx->vis[i];
        if (!v->obj) continue;
        bool show = cl_vis_ok(v, tm);
        bool hidden = lv_obj_has_flag(v->obj, LV_OBJ_FLAG_HIDDEN);
        if (show && hidden) lv_obj_clear_flag(v->obj, LV_OBJ_FLAG_HIDDEN);
        if (!show && !hidden) lv_obj_add_flag(v->obj, LV_OBJ_FLAG_HIDDEN);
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
    (void)e;
    if (s_pending_channel >= 0) {
        esp_err_t err = hmi_can_test_output(s_pending_channel, s_pending_ms);
        if (err == ESP_ERR_TIMEOUT || err == ESP_ERR_INVALID_RESPONSE)
            hmi_can_test_output(s_pending_channel, 0);
        cl_toast(err == ESP_OK ? "Сигнал выхода подтверждён" : "Нет подтверждения теста",
                 err == ESP_OK);
    } else if (s_pending_cmd[0]) {
        bool ok = hmi_can_enqueue_cmd(s_pending_cmd) == ESP_OK;
        cl_toast(ok ? s_pending_msg : "CAN занят", ok);
        s_pending_cmd[0] = '\0';
    }
    cl_confirm_close();
}

/* Общее подтверждение опасной команды. */
static void cl_confirm_show(const char *cmd, const char *title,
                            const char *sub, const char *yes_text)
{
    cl_confirm_close();
    s_pending_channel = -1;
    snprintf(s_pending_cmd, sizeof(s_pending_cmd), "%s", cmd ? cmd : "");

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
    lv_label_set_text(t, title ? title : "ПОДТВЕРДИТЕ КОМАНДУ");
    lv_obj_set_style_text_font(t, &cyr_18, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_NEON_CYAN), 0);
    lv_obj_t *n = lv_label_create(s_confirm);
    lv_label_set_text(n, sub && sub[0] ? sub : "команда");
    lv_obj_set_style_text_font(n, &cyr_16, 0);
    lv_obj_set_style_text_color(n, lv_color_hex(UI_WHITE), 0);
    lv_obj_t *t2 = lv_label_create(s_confirm);
    lv_label_set_text(t2, "Проверьте, что это безопасно.");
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
    lv_obj_add_event_cb(yes, cl_confirm_ok, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yl = lv_label_create(yes);
    lv_label_set_text(yl, yes_text && yes_text[0] ? yes_text : "ВЫПОЛНИТЬ");
    lv_obj_set_style_text_font(yl, &cyr_14, 0);
    lv_obj_center(yl);
}

static void cl_send_or_confirm(cJSON *L, const char *cmd, const char *msg)
{
    if (cl_bool(L, "confirm", false)) {
        snprintf(s_pending_msg, sizeof(s_pending_msg), "%s", msg ? msg : "Команда");
        cl_confirm_show(cmd, "ПОДТВЕРДИТЕ КОМАНДУ", msg, "ВЫПОЛНИТЬ");
    } else {
        bool ok = hmi_can_enqueue_cmd(cmd) == ESP_OK;
        cl_toast(ok ? msg : "CAN занят", ok);
    }
}

static void cl_actuator_confirm(int ch, int ms)
{
    if (!can_hmi_test_supported(ch) || ms < 100 || ms > (int)CAN_HMI_TEST_MAX_MS) {
        cl_toast("Канал или длительность теста не поддерживается", false);
        return;
    }
    static const char *names[] = {"Клапан голов", "Клапан тела", "Клапан хвостов",
                                  "Мешалка", "Насос охлаждения"};
    char label[96];
    snprintf(label, sizeof(label), "%s · %d мс", names[ch - 2], ms);
    cl_confirm_show(NULL, "ПРОВЕРКА ИСПОЛНИТЕЛЯ", label, "ТЕСТ");
    s_pending_channel = ch;
    s_pending_ms = ms;
}

static void cl_actuator_cb(lv_event_t *e)
{
    cJSON *L = lv_event_get_user_data(e);
    cl_actuator_confirm(cl_num(L, "channel", -1), cl_num(L, "ms", 3000));
}

static void cl_button_cb(lv_event_t *e)
{
    cJSON *L = (cJSON *)lv_event_get_user_data(e);
    if (!L) return;
    const char *act = cl_str(L, "action", "");
    int mode = cl_num(L, "mode", -1);
    char cmd[192];
    char msg[96];

    if (!strcmp(act, "start")) {
        const char *key = cl_mode_key(mode >= 0 ? mode : s_cur_mode_hint);
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"start\",\"mode\":\"%s\"}", key);
        cl_send_or_confirm(L, cmd, "Пуск режима");
    } else if (!strcmp(act, "stop")) {
        cl_send_or_confirm(L, "{\"cmd\":\"stop\"}", "Стоп");
    } else if (!strcmp(act, "power")) {
        int v = cl_num(L, "value", 0);
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"power\",\"value\":%d}", v);
        snprintf(msg, sizeof(msg), "Мощность %d%%", v);
        cl_send_or_confirm(L, cmd, msg);
    } else if (!strcmp(act, "setpoint")) {
        int m = mode >= 0 ? mode : s_cur_mode_hint;
        int field = cl_num(L, "field", 0);
        double value = cl_dnum(L, "value", 0.0);
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,\"value\":%.3f}",
                 m, field, value);
        snprintf(msg, sizeof(msg), "Уставка: %.3g", value);
        cl_send_or_confirm(L, cmd, msg);
    } else if (!strcmp(act, "reset_mode")) {
        int m = mode >= 0 ? mode : s_cur_mode_hint;
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"mode_settings_reset\",\"mode\":%d}", m);
        cl_send_or_confirm(L, cmd, "Сброс уставок режима");
    } else if (!strcmp(act, "safety_reset")) {
        cl_send_or_confirm(L, "{\"cmd\":\"safety_reset\"}", "Сброс аварий");
    } else if (!strcmp(act, "overflow_reset")) {
        cl_send_or_confirm(L, "{\"cmd\":\"overflow_reset\"}", "Сброс переполнения");
    } else if (!strcmp(act, "boost_start")) {
        cl_send_or_confirm(L, "{\"cmd\":\"boost\",\"action\":\"start\"}", "Разгон: старт");
    } else if (!strcmp(act, "boost_stop")) {
        cl_send_or_confirm(L, "{\"cmd\":\"boost\",\"action\":\"stop\"}", "Разгон: стоп");
    } else if (!strcmp(act, "pid_autotune_start")) {
        cl_send_or_confirm(L, "{\"cmd\":\"pid_autotune_start\"}", "PID автотюн: старт");
    } else if (!strcmp(act, "pid_autotune_stop")) {
        cl_send_or_confirm(L, "{\"cmd\":\"pid_autotune_stop\"}", "PID автотюн: стоп");
    } else if (!strcmp(act, "mode")) {
        if (mode >= 0) ui_state_mode_select(mode);
    } else if (!strcmp(act, "actuator_test")) {
        cl_actuator_confirm(cl_num(L, "channel", -1), cl_num(L, "ms", 3000));
    } else if (!strcmp(act, "back")) {
        ui_nav_back();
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
    } else {
        cl_toast("Действие не поддержано", false);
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
    if (s_input) { lv_obj_del(s_input); s_input = NULL; }
    if (ctx->timer) { lv_timer_del(ctx->timer); ctx->timer = NULL; }
    if (ctx->json) { cJSON_Delete(ctx->json); ctx->json = NULL; }
    free(ctx);
}

static void cl_parse_vis(cl_ctx_t *ctx, lv_obj_t *o, cJSON *L)
{
    cJSON *c = cJSON_GetObjectItemCaseSensitive(L, "show_if");
    if (!cJSON_IsObject(c) || ctx->nvis >= CL_MAX_VIS) return;
    const char *kind = cl_str(c, "kind", "");
    if (!kind[0]) return;
    cl_vis_t *v = &ctx->vis[ctx->nvis++];
    v->obj = o;
    v->kind = kind;
    v->id = cl_str(c, "id", "");
    const char *op = cl_str(c, "op", ">");
    v->op = !strcmp(op, "<") ? 1 : !strcmp(op, ">=") ? 2 :
            !strcmp(op, "<=") ? 3 : 0;
    v->value = cl_dnum(c, "value", 0);
    v->on = cl_bool(c, "on", true);
}

/* --------------------------------------------------------- slider/input */

static void cl_slider_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_RELEASED && code != LV_EVENT_VALUE_CHANGED) return;
    cJSON *L = (cJSON *)lv_event_get_user_data(e);
    lv_obj_t *s = lv_event_get_target(e);
    if (!L || !s) return;

    double lo = cl_dnum(L, "min", 0);
    double hi = cl_dnum(L, "max", 100);
    int scale = (hi - lo) <= 200 ? 10 : 1;
    double v = lv_slider_get_value(s) / (double)scale;

    lv_obj_t *lbl = (lv_obj_t *)lv_obj_get_user_data(s);
    if (lbl) {
        char b[32];
        if (scale == 10) snprintf(b, sizeof(b), "%.1f", v);
        else snprintf(b, sizeof(b), "%.0f", v);
        lv_label_set_text(lbl, b);
    }
    if (code != LV_EVENT_RELEASED) return;

    char cmd[192], msg[96];
    int mode = cl_num(L, "mode", -1);
    if (!strcmp(cl_str(L, "action", "power"), "power")) {
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"power\",\"value\":%d}",
                 (int)lround(v));
        snprintf(msg, sizeof(msg), "Мощность %d%%", (int)lround(v));
    } else {
        int m = mode >= 0 ? mode : s_cur_mode_hint;
        int field = cl_num(L, "field", 0);
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,\"value\":%.3f}",
                 m, field, v);
        snprintf(msg, sizeof(msg), "Уставка: %.3g", v);
    }
    cl_send_or_confirm(L, cmd, msg);
}

static lv_obj_t *s_input_ta;
static lv_obj_t *s_input_lbl;
static cJSON *s_input_L;

static void cl_input_close(void)
{
    if (s_input) { lv_obj_del(s_input); s_input = NULL; }
    s_input_ta = NULL;
    s_input_lbl = NULL;
    s_input_L = NULL;
}

static void cl_input_cancel(lv_event_t *e)
{
    (void)e;
    cl_input_close();
}

static void cl_input_ok(lv_event_t *e)
{
    (void)e;
    if (!s_input_L || !s_input_ta) return;
    cJSON *L = s_input_L;
    double lo = cl_dnum(L, "min", 0);
    double hi = cl_dnum(L, "max", 100);
    double v = strtod(lv_textarea_get_text(s_input_ta), NULL);
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    cJSON_ReplaceItemInObjectCaseSensitive(L, "value", cJSON_CreateNumber(v));
    if (s_input_lbl) {
        char b[32];
        snprintf(b, sizeof(b), "%.3g", v);
        lv_label_set_text(s_input_lbl, b);
    }
    cl_input_close();

    char cmd[192], msg[96];
    if (!strcmp(cl_str(L, "action", "power"), "power")) {
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"power\",\"value\":%d}",
                 (int)lround(v));
        snprintf(msg, sizeof(msg), "Мощность %d%%", (int)lround(v));
    } else {
        int m = cl_num(L, "mode", -1);
        if (m < 0) m = s_cur_mode_hint;
        int field = cl_num(L, "field", 0);
        snprintf(cmd, sizeof(cmd),
                 "{\"cmd\":\"mode_settings_set\",\"mode\":%d,\"field\":%d,\"value\":%.3f}",
                 m, field, v);
        snprintf(msg, sizeof(msg), "Уставка: %.3g", v);
    }
    cl_send_or_confirm(L, cmd, msg);
}

static void cl_input_open(cJSON *L)
{
    cl_input_close();
    s_input_L = L;
    lv_obj_t *top = lv_layer_top();
    s_input = lv_obj_create(top);
    lv_obj_set_size(s_input, 520, 380);
    lv_obj_center(s_input);
    lv_obj_set_style_bg_color(s_input, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(s_input, lv_color_hex(UI_NEON_BLUE), 0);
    lv_obj_set_style_border_width(s_input, 2, 0);
    lv_obj_set_style_radius(s_input, 14, 0);
    lv_obj_set_style_pad_all(s_input, 12, 0);
    lv_obj_set_style_pad_gap(s_input, 8, 0);
    lv_obj_clear_flag(s_input, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_input, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_input, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *t = lv_label_create(s_input);
    lv_label_set_text(t, cl_str(L, "label", "ВВОД ЗНАЧЕНИЯ"));
    lv_obj_set_style_text_font(t, &cyr_16, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_NEON_CYAN), 0);

    s_input_ta = lv_textarea_create(s_input);
    lv_obj_set_size(s_input_ta, LV_PCT(100), 48);
    lv_textarea_set_one_line(s_input_ta, true);
    lv_textarea_set_accepted_chars(s_input_ta, "0123456789.-");
    char init[32];
    snprintf(init, sizeof(init), "%.3g", cl_dnum(L, "value", 0));
    lv_textarea_set_text(s_input_ta, init);
    lv_obj_set_style_text_font(s_input_ta, &cyr_18, 0);

    lv_obj_t *kb = lv_keyboard_create(s_input);
    lv_obj_set_size(kb, 496, 170);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_NUMBER);
    lv_keyboard_set_textarea(kb, s_input_ta);

    lv_obj_t *row = lv_obj_create(s_input);
    lv_obj_set_size(row, LV_PCT(100), 44);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 10, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *no = lv_btn_create(row);
    lv_obj_set_flex_grow(no, 1);
    lv_obj_set_height(no, 40);
    lv_obj_set_style_bg_color(no, lv_color_hex(UI_HMI_PANEL_BG), 0);
    lv_obj_set_style_border_color(no, lv_color_hex(UI_HMI_BORDER), 0);
    lv_obj_set_style_border_width(no, 1, 0);
    lv_obj_add_event_cb(no, cl_input_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *nl = lv_label_create(no);
    lv_label_set_text(nl, "ОТМЕНА");
    lv_obj_set_style_text_font(nl, &cyr_14, 0);
    lv_obj_center(nl);

    lv_obj_t *yes = lv_btn_create(row);
    lv_obj_set_flex_grow(yes, 1);
    lv_obj_set_height(yes, 40);
    lv_obj_set_style_bg_color(yes, lv_color_hex(UI_NEON_BLUE), 0);
    lv_obj_add_event_cb(yes, cl_input_ok, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yl = lv_label_create(yes);
    lv_label_set_text(yl, "ОТПРАВИТЬ");
    lv_obj_set_style_text_font(yl, &cyr_14, 0);
    lv_obj_center(yl);
}

static void cl_input_cb(lv_event_t *e)
{
    cJSON *L = (cJSON *)lv_event_get_user_data(e);
    lv_obj_t *o = lv_event_get_target(e);
    lv_obj_t *lbl = o ? (lv_obj_t *)lv_obj_get_user_data(o) : NULL;
    if (L) {
        cl_input_open(L);
        s_input_lbl = lbl;
    }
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
        if (cl_bool(L, "hidden", false)) { lv_obj_del(o); continue; }
        cl_parse_vis(ctx, o, L);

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
                cl_bind_thresholds(b, L, UI_WHITE);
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
            lv_obj_t *l = lv_label_create(o);
            lv_label_set_text(l, cl_str(L, "text", ""));
            lv_obj_set_style_text_font(l, cl_font(cl_num(L, "font", 16)), 0);
            lv_obj_set_style_text_color(l,
                cl_color(cl_str(L, "color", "#E6EEF8"), UI_WHITE), 0);
            lv_obj_set_style_text_opa(l, cl_opa(L, "text_opacity", 100), 0);
            const char *align = cl_str(L, "align", "left");
            lv_obj_set_style_text_align(l,
                !strcmp(align, "left") ? LV_TEXT_ALIGN_LEFT :
                !strcmp(align, "right") ? LV_TEXT_ALIGN_RIGHT :
                                          LV_TEXT_ALIGN_CENTER, 0);
            const char *wrap = cl_str(L, "wrap", "clip");
            lv_label_set_long_mode(l,
                !strcmp(wrap, "wrap") ? LV_LABEL_LONG_WRAP :
                !strcmp(wrap, "dots") ? LV_LABEL_LONG_DOT :
                                        LV_LABEL_LONG_CLIP);
            lv_obj_set_width(l, LV_PCT(100));
            lv_obj_set_height(l, LV_PCT(100));
            int ls = cl_num(L, "line_space", 0);
            if (ls) lv_obj_set_style_text_line_space(l, ls, 0);
            const char *va = cl_str(L, "valign", "middle");
            lv_obj_align(l,
                !strcmp(va, "top") ? LV_ALIGN_TOP_LEFT :
                !strcmp(va, "bottom") ? LV_ALIGN_BOTTOM_LEFT :
                                        LV_ALIGN_LEFT_MID, 0, 0);
        } else if (!strcmp(type, "rect")) {
            lv_obj_set_style_bg_color(o, cl_color(cl_str(L, "color", "#121D2A"),
                                                  UI_HMI_PANEL_BG), 0);
            lv_obj_set_style_bg_opa(o, cl_opa(L, "bg_opacity", 100), 0);
            lv_obj_set_style_radius(o, cl_radius(L, 0), 0);
            int bw = cl_num(L, "border_width", 0);
            if (bw > 0) {
                lv_obj_set_style_border_width(o, bw, 0);
                lv_obj_set_style_border_color(o,
                    cl_color(cl_str(L, "border_color", "#223247"), UI_HMI_BORDER), 0);
            }
        } else if (!strcmp(type, "bar")) {
            const char *sid = cl_str(L, "sensor", "lv");
            int lo = cl_num(L, "min", 0);
            int hi = cl_num(L, "max", 100);
            if (hi <= lo) hi = lo + 1;
            lv_obj_t *bar = lv_bar_create(o);
            lv_obj_set_size(bar, LV_PCT(100), LV_PCT(100));
            lv_bar_set_range(bar, lo, hi);
            lv_bar_set_value(bar, lo, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(bar,
                cl_color(cl_str(L, "bg_color", "#121D2A"), UI_HMI_PANEL_BG),
                LV_PART_MAIN);
            lv_obj_set_style_bg_opa(bar, cl_opa(L, "bg_opacity", 100),
                                    LV_PART_MAIN);
            lv_obj_set_style_bg_color(bar,
                cl_color(cl_str(L, "color", "#1E90FF"), UI_NEON_BLUE),
                LV_PART_INDICATOR);
            lv_obj_set_style_radius(bar, cl_radius(L, 10), LV_PART_MAIN);
            lv_obj_set_style_radius(bar, cl_radius(L, 10), LV_PART_INDICATOR);
            lv_obj_set_style_border_width(bar, 0, 0);
            lv_obj_set_style_pad_all(bar, 0, 0);
            lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE |
                                   LV_OBJ_FLAG_CLICKABLE);

            const char *cap = cl_str(L, "label", "");
            lv_obj_t *val = NULL;
            if (cap[0]) {
                lv_obj_t *c = lv_label_create(o);
                lv_label_set_text(c, cap);
                lv_obj_set_style_text_font(c, &cyr_12, 0);
                lv_obj_set_style_text_color(c, lv_color_hex(UI_MUTED_BLUE), 0);
                lv_obj_align(c, LV_ALIGN_TOP_LEFT, 8, 3);
            }
            if (cl_bool(L, "show_value", true)) {
                val = lv_label_create(o);
                lv_label_set_text(val, "—");
                lv_obj_set_style_text_font(val, cl_font(cl_num(L, "font", 14)), 0);
                lv_obj_set_style_text_color(val,
                    cl_color(cl_str(L, "color", "#FFFFFF"), UI_WHITE), 0);
                lv_obj_align(val, LV_ALIGN_RIGHT_MID, -8, 0);
            }
            if (ctx->nbinds < CL_MAX_BINDS) {
                cl_bind_t *b = &ctx->binds[ctx->nbinds++];
                b->kind = 2; b->bar = bar; b->lbl = val;
                b->sensor = sid; b->fmt = cl_str(L, "format", "%.0f");
                b->min = lo; b->max = hi;
                cl_bind_thresholds(b, L, UI_WHITE);
            }
        } else if (!strcmp(type, "chart")) {
            int lo = cl_num(L, "min", 0);
            int hi = cl_num(L, "max", 100);
            if (hi <= lo) hi = lo + 1;
            int points = cl_num(L, "points", 60);
            if (points < 10) points = 10;
            if (points > 120) points = 120;
            lv_obj_t *ch = lv_chart_create(o);
            int legend = cl_bool(L, "legend", true);
            int lh = legend ? 18 : 0;
            int ch_h = cl_num(L, "h", 40);
            if (lh >= ch_h) lh = 0;
            lv_obj_set_size(ch, LV_PCT(100), lh ? (ch_h - lh) : LV_PCT(100));
            lv_obj_set_pos(ch, 0, lh);
            lv_chart_set_type(ch, LV_CHART_TYPE_LINE);
            lv_chart_set_point_count(ch, (uint16_t)points);
            lv_chart_set_range(ch, LV_CHART_AXIS_PRIMARY_Y, lo, hi);
            lv_chart_set_div_line_count(ch, 0, 0);
            lv_obj_set_style_bg_color(ch,
                cl_color(cl_str(L, "bg_color", "#0B1118"), UI_HMI_BG_DEEP), 0);
            lv_obj_set_style_bg_opa(ch, cl_opa(L, "bg_opacity", 100), 0);
            lv_obj_set_style_border_width(ch, 0, 0);
            lv_obj_set_style_radius(ch, cl_radius(L, 10), 0);
            lv_obj_set_style_pad_all(ch, 2, 0);

            lv_obj_t *lrow = NULL;
            if (lh) {
                lrow = lv_obj_create(o);
                lv_obj_set_pos(lrow, 0, 0);
                lv_obj_set_size(lrow, LV_PCT(100), lh);
                lv_obj_set_style_bg_opa(lrow, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(lrow, 0, 0);
                lv_obj_set_style_pad_all(lrow, 0, 0);
                lv_obj_set_style_pad_gap(lrow, 8, 0);
                lv_obj_set_flex_flow(lrow, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(lrow, LV_FLEX_ALIGN_START,
                                      LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_clear_flag(lrow, LV_OBJ_FLAG_SCROLLABLE |
                                        LV_OBJ_FLAG_CLICKABLE);
            }

            cJSON *arr = cJSON_GetObjectItemCaseSensitive(L, "series");
            int ns = (cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0)
                     ? cJSON_GetArraySize(arr) : 1;
            if (ns > 4) ns = 4;
            for (int si = 0; si < ns; si++) {
                cJSON *S = (cJSON_IsArray(arr) && si < cJSON_GetArraySize(arr))
                           ? cJSON_GetArrayItem(arr, si) : L;
                if (!cJSON_IsObject(S)) S = L;
                const char *sid = cl_str(S, "sensor", cl_str(L, "sensor", "tc"));
                uint32_t col = cl_hex(cl_str(S, "color",
                    cl_str(L, "color", "#22D3EE")), UI_NEON_CYAN);
                lv_chart_series_t *ser = lv_chart_add_series(ch,
                    lv_color_hex(col), LV_CHART_AXIS_PRIMARY_Y);
                for (int k = 0; k < points; k++)
                    lv_chart_set_next_value(ch, ser, lo);
                if (ctx->nbinds < CL_MAX_BINDS) {
                    cl_bind_t *b = &ctx->binds[ctx->nbinds++];
                    b->kind = 3; b->chart = ch; b->series = ser;
                    b->sensor = sid; b->min = lo; b->max = hi; b->points = points;
                }
                if (lrow) {
                    lv_obj_t *lb = lv_label_create(lrow);
                    lv_label_set_text(lb, cl_str(S, "label", sid));
                    lv_obj_set_style_text_font(lb, &cyr_12, 0);
                    lv_obj_set_style_text_color(lb, lv_color_hex(col), 0);
                }
            }
            if (cl_bool(L, "show_stages", false) &&
                ctx->ncharts < CL_MAX_CHARTS) {
                cl_chart_t *c = &ctx->charts[ctx->ncharts++];
                c->root = o;
                c->chart = ch;
                c->points = points;
                c->width = cl_num(L, "w", 100);
                c->top = lh;
                c->last_stg = -1;
                c->color = cl_hex(cl_str(L, "stage_color", "#F59E0B"), 0xF59E0B);
            }
        } else if (!strcmp(type, "alarm")) {
            uint32_t on_c = cl_hex(cl_str(L, "color", "#7F1D1D"), 0x7F1D1D);
            uint32_t off_c = cl_hex(cl_str(L, "normal_color", "#14532D"), 0x14532D);
            lv_obj_set_style_bg_color(o, lv_color_hex(on_c), 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(o, cl_radius(L, 10), 0);
            lv_obj_t *l = lv_label_create(o);
            lv_label_set_text(l, cl_str(L, "text", "АВАРИИ: {}"));
            lv_obj_set_style_text_font(l, cl_font(cl_num(L, "font", 16)), 0);
            lv_obj_set_style_text_color(l, lv_color_hex(UI_WHITE), 0);
            lv_obj_center(l);
            if (ctx->nbinds < CL_MAX_BINDS) {
                cl_bind_t *b = &ctx->binds[ctx->nbinds++];
                b->kind = 4; b->obj = o; b->lbl = l;
                b->on_text = cl_str(L, "text", "АВАРИИ: {}");
                b->off_text = cl_str(L, "normal_text", "Норма");
                b->on_color = on_c; b->off_color = off_c;
            }
        } else if (!strcmp(type, "slider")) {
            int lo = cl_num(L, "min", 0);
            int hi = cl_num(L, "max", 100);
            if (hi <= lo) hi = lo + 1;
            int scale = (hi - lo) <= 200 ? 10 : 1;
            int val0 = cl_num(L, "value", lo);
            if (val0 < lo) val0 = lo;
            if (val0 > hi) val0 = hi;
            const char *cap = cl_str(L, "label", "");
            if (cap[0]) {
                lv_obj_t *c = lv_label_create(o);
                lv_label_set_text(c, cap);
                lv_obj_set_style_text_font(c, &cyr_12, 0);
                lv_obj_set_style_text_color(c, lv_color_hex(UI_MUTED_BLUE), 0);
                lv_obj_align(c, LV_ALIGN_TOP_LEFT, 0, 0);
            }
            lv_obj_t *s = lv_slider_create(o);
            lv_obj_set_size(s, LV_PCT(100), 10);
            lv_slider_set_range(s, lo * scale, hi * scale);
            lv_slider_set_value(s, val0 * scale, LV_ANIM_OFF);
            lv_obj_align(s, LV_ALIGN_CENTER, 0, 4);
            lv_obj_set_style_bg_color(s, lv_color_hex(UI_HMI_BORDER),
                                      LV_PART_MAIN);
            lv_obj_set_style_bg_color(s,
                cl_color(cl_str(L, "color", "#1E90FF"), UI_NEON_BLUE),
                LV_PART_INDICATOR);
            lv_obj_set_style_bg_color(s, lv_color_hex(UI_WHITE),
                                      LV_PART_KNOB);
            lv_obj_set_style_pad_all(s, 0, 0);
            lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
            lv_obj_t *v = lv_label_create(o);
            lv_label_set_text_fmt(v, "%.1f", (double)val0);
            lv_obj_set_style_text_font(v, &cyr_14, 0);
            lv_obj_set_style_text_color(v, lv_color_hex(UI_WHITE), 0);
            lv_obj_align(v, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
            lv_obj_set_user_data(s, v);
            lv_obj_add_event_cb(s, cl_slider_cb, LV_EVENT_ALL, L);
        } else if (!strcmp(type, "input")) {
            lv_obj_set_style_bg_color(o,
                cl_color(cl_str(L, "color", "#121D2A"), UI_HMI_PANEL_BG), 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(o, cl_radius(L, 10), 0);
            lv_obj_set_style_border_width(o, 1, 0);
            lv_obj_set_style_border_color(o, lv_color_hex(UI_HMI_BORDER), 0);
            lv_obj_t *l = lv_label_create(o);
            char buf[32];
            snprintf(buf, sizeof(buf), "%.3g", cl_dnum(L, "value", 0));
            lv_label_set_text(l, buf);
            lv_obj_set_style_text_font(l, &cyr_18, 0);
            lv_obj_set_style_text_color(l, lv_color_hex(UI_WHITE), 0);
            lv_obj_align(l, LV_ALIGN_LEFT_MID, 12, 2);
            lv_obj_set_user_data(o, l);
            lv_obj_t *pen = lv_label_create(o);
            lv_label_set_text(pen, LV_SYMBOL_EDIT);
            lv_obj_set_style_text_color(pen, lv_color_hex(UI_MUTED_BLUE), 0);
            lv_obj_align(pen, LV_ALIGN_RIGHT_MID, -10, 0);
            const char *cap = cl_str(L, "label", "");
            if (cap[0]) {
                lv_obj_t *c = lv_label_create(o);
                lv_label_set_text(c, cap);
                lv_obj_set_style_text_font(c, &cyr_12, 0);
                lv_obj_set_style_text_color(c, lv_color_hex(UI_MUTED_BLUE), 0);
                lv_obj_align(c, LV_ALIGN_BOTTOM_LEFT, 10, 0);
            }
            lv_obj_add_event_cb(o, cl_input_cb, LV_EVENT_CLICKED, L);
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
