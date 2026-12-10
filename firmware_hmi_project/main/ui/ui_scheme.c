#include "ui_scheme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "design_tokens.h"
#include "esp_log.h"
#include "hmi_can.h"
#include "hmi_storage.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"

#define TAG "ui_scheme"

#define SCHEME_MAX_BLOCKS  64
#define SCHEME_MAX_FILE    16384
#define SCHEME_TICK_MS     250
#define SCHEME_ARG_NONE    (-1000000)
#define SCHEME_SHOWN_MAX   24
#define SCHEME_PATH_MAX    80
#define SCHEME_IMAGE_MAX_PIXELS (800 * 480)
#define SCHEME_IMAGE_BOX_W 160
#define SCHEME_IMAGE_BOX_H 80

typedef enum { B_PANEL, B_TEXT, B_VALUE, B_BUTTON, B_IMAGE } block_kind_t;
typedef enum { SRC_NONE, SRC_MODE_FIELD, SRC_PARAM } source_kind_t;
typedef enum { ACT_NONE, ACT_CMD, ACT_PARAM_EDIT, ACT_ACTUATOR } action_kind_t;

typedef struct {
    block_kind_t kind;
    source_kind_t src;
    action_kind_t act;

    int src_mode;
    int src_field;
    int src_index;
    int decimals;
    char suffix[8];

    /* Действие: команда, уставка или проверка канала. */
    char cmd[24];
    int a_mode;
    int a_field;
    int a_value;
    int a_channel;
    int a_ms;
    float a_min;
    float a_max;
    int a_dec;
    char a_suffix[8];
    bool a_confirm;

    char shown[SCHEME_SHOWN_MAX];
    lv_obj_t *obj;
    lv_obj_t *lbl;
} block_t;

static lv_obj_t *s_root;
static lv_timer_t *s_timer;
static int s_count;
static int s_cursor;
static int s_pending = -1;
static block_t s_blocks[SCHEME_MAX_BLOCKS];

/* ------------------------------------------------------------- разбор JSON */

static int arg_int(const cJSON *o, const char *key, int def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(it)) return def;
    return it->valueint;
}

static double arg_num(const cJSON *o, const char *key, double def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(it)) return def;
    return it->valuedouble;
}

static bool arg_bool(const cJSON *o, const char *key, bool def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it);
    return def;
}

static void arg_str(const cJSON *o, const char *key, char *out, size_t len)
{
    out[0] = 0;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsString(it) && it->valuestring)
        snprintf(out, len, "%s", it->valuestring);
}

static lv_color_t arg_color(const cJSON *o, const char *key, uint32_t def)
{
    char buf[16];
    arg_str(o, key, buf, sizeof(buf));
    if (buf[0] == 0) return lv_color_hex(def);
    const char *s = buf[0] == '#' ? buf + 1 : buf;
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s || (end && *end != '\0') || v > 0xFFFFFFUL) return lv_color_hex(def);
    return lv_color_hex((uint32_t)v);
}

static const lv_font_t *arg_font(const cJSON *o, int def)
{
    switch (arg_int(o, "font", def)) {
    case 12: return &cyr_12;
    case 14: return &cyr_14;
    case 16: return &cyr_16;
    case 18: return &cyr_18;
    case 20: return &cyr_20;
    case 24: return &cyr_24;
    case 28: return &cyr_28;
    case 32: return &cyr_32;
    default: return &cyr_16;
    }
}

static lv_text_align_t arg_align(const cJSON *o)
{
    char buf[12];
    arg_str(o, "align", buf, sizeof(buf));
    if (strcmp(buf, "center") == 0) return LV_TEXT_ALIGN_CENTER;
    if (strcmp(buf, "right") == 0) return LV_TEXT_ALIGN_RIGHT;
    return LV_TEXT_ALIGN_LEFT;
}

/* ------------------------------------------------------------- построение */

static void place(lv_obj_t *o, const cJSON *b)
{
    int32_t x = arg_int(b, "x", 0);
    int32_t y = arg_int(b, "y", 0);
    int32_t w = arg_int(b, "w", 0);
    int32_t h = arg_int(b, "h", 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w > 0 ? w : LV_SIZE_CONTENT, h > 0 ? h : LV_SIZE_CONTENT);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
}

static lv_obj_t *make_panel(const cJSON *b)
{
    lv_obj_t *p = lv_obj_create(s_root);
    if (!p) return NULL;
    place(p, b);
    lv_obj_set_style_radius(p, arg_int(b, "radius", 10), 0);
    lv_obj_set_style_bg_color(p, arg_color(b, "color", DT_COLOR_HMI_PANEL_BG), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, arg_color(b, "border", DT_COLOR_HMI_PANEL_BORDER), 0);
    lv_obj_set_style_border_width(p, arg_int(b, "border_width", 1), 0);
    return p;
}

/* Путь картинки на карте: "images/cube.png" -> "S:/images/cube.png".
 * Принимаем и полный путь "/sdcard/images/cube.png". */
static bool image_path(const char *file, char *out, size_t len)
{
    if (!file || !file[0]) return false;
    const char *p = file;
    if (p[0] == 'S' && p[1] == ':') p += 2;
    size_t root = strlen(HMI_SD_MOUNT_POINT);
    if (strncmp(p, HMI_SD_MOUNT_POINT, root) == 0) p += root;
    while (*p == '/' || *p == '\\') p++;
    if (!*p || strstr(p, "..")) return false;
    snprintf(out, len, "S:/%s", p);
    return true;
}

static lv_obj_t *make_label(lv_obj_t *parent, const cJSON *b, const char *text,
                            uint32_t color_def)
{
    lv_obj_t *l = lv_label_create(parent);
    if (!l) return NULL;
    lv_label_set_text(l, text ? text : "");
    lv_obj_set_style_text_font(l, arg_font(b, 16), 0);
    lv_obj_set_style_text_color(l, arg_color(b, "text_color", color_def), 0);
    lv_obj_set_style_text_align(l, arg_align(b), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    return l;
}

static void block_clicked(lv_event_t *e);

static void make_clickable(lv_obj_t *o, int idx)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, block_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
}

/* Рамка на месте картинки, если файла нет на карте или он слишком большой. */
static lv_obj_t *make_image_missing(const cJSON *b, const char *name, const char *reason)
{
    lv_obj_t *p = lv_obj_create(s_root);
    if (!p) return NULL;
    lv_obj_set_pos(p, arg_int(b, "x", 0), arg_int(b, "y", 0));
    lv_obj_set_size(p, arg_int(b, "w", SCHEME_IMAGE_BOX_W),
                    arg_int(b, "h", SCHEME_IMAGE_BOX_H));
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(p, 8, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(0x1A0E12), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(0x6B3035), 0);
    lv_obj_set_style_pad_all(p, 4, 0);

    lv_obj_t *l = lv_label_create(p);
    if (l) {
        lv_label_set_text_fmt(l, "%s\n%s", reason, name);
        lv_obj_set_style_text_font(l, &cyr_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0xC9A0A6), 0);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(l, LV_PCT(100));
        lv_obj_center(l);
    }
    return p;
}

/* Картинка с TF-карты. Размер берётся из файла, поворот — вокруг центра.
 * Данные файла LVGL читает по мере отрисовки и хранит в кеше картинок,
 * в оперативную память целиком файл не грузится. */
static bool make_image(const cJSON *b, block_t *blk)
{
    char file[48];
    char src[SCHEME_PATH_MAX];
    arg_str(b, "file", file, sizeof(file));
    if (!image_path(file, src, sizeof(src))) {
        ESP_LOGW(TAG, "image block: no \"file\"");
        return false;
    }

    lv_img_header_t info;
    if (lv_img_decoder_get_info(src, &info) != LV_RES_OK || info.w == 0 || info.h == 0) {
        ESP_LOGW(TAG, "image not found: %s", src);
        blk->obj = make_image_missing(b, file, "нет картинки");
        return blk->obj != NULL;
    }
    if ((int32_t)info.w * (int32_t)info.h > SCHEME_IMAGE_MAX_PIXELS) {
        ESP_LOGW(TAG, "image too big: %s %ux%u", src, (unsigned)info.w, (unsigned)info.h);
        blk->obj = make_image_missing(b, file, "картинка большая");
        return blk->obj != NULL;
    }

    lv_obj_t *img = lv_img_create(s_root);
    if (!img) return false;
    lv_img_set_src(img, src);
    lv_obj_set_pos(img, arg_int(b, "x", 0), arg_int(b, "y", 0));
    lv_obj_clear_flag(img, LV_OBJ_FLAG_SCROLLABLE);

    int deg = arg_int(b, "rotate", 0);
    deg = ((deg % 360) + 360) % 360;
    if (deg != 0) {
        lv_img_set_pivot(img, info.w / 2, info.h / 2);
        lv_img_set_angle(img, (int16_t)(deg * 10));
    }
    blk->obj = img;
    return true;
}

/* ---------------------------------------------------------------- действия */

static void send_cmd(const block_t *b)
{
    if (b->cmd[0] == 0) return;
    cJSON *r = cJSON_CreateObject();
    if (!r) return;
    cJSON_AddStringToObject(r, "cmd", b->cmd);
    if (b->a_mode != SCHEME_ARG_NONE) cJSON_AddNumberToObject(r, "mode", b->a_mode);
    if (b->a_field != SCHEME_ARG_NONE) cJSON_AddNumberToObject(r, "field", b->a_field);
    if (b->a_channel != SCHEME_ARG_NONE) cJSON_AddNumberToObject(r, "channel", b->a_channel);
    if (b->a_value != SCHEME_ARG_NONE) cJSON_AddNumberToObject(r, "value", b->a_value);
    if (b->a_ms != SCHEME_ARG_NONE) cJSON_AddNumberToObject(r, "ms", b->a_ms);
    char *s = cJSON_PrintUnformatted(r);
    if (s) {
        if (hmi_can_enqueue_cmd(s) != ESP_OK)
            ESP_LOGW(TAG, "CAN busy: %s", s);
        cJSON_free(s);
    }
    cJSON_Delete(r);
}

static void send_actuator(const block_t *b)
{
    if (b->a_channel < 0) return;
    cJSON *r = cJSON_CreateObject();
    if (!r) return;
    cJSON_AddStringToObject(r, "cmd", "actuator_test");
    cJSON_AddNumberToObject(r, "channel", b->a_channel);
    cJSON_AddNumberToObject(r, "ms", b->a_ms > 0 ? b->a_ms : 3000);
    char *s = cJSON_PrintUnformatted(r);
    if (s) {
        hmi_can_enqueue_cmd(s);
        cJSON_free(s);
    }
    cJSON_Delete(r);
}

static void send_setpoint(const block_t *b, float v)
{
    if (b->a_field < 0) return;
    cJSON *r = cJSON_CreateObject();
    if (!r) return;
    cJSON_AddStringToObject(r, "cmd", "mode_settings_set");
    cJSON_AddNumberToObject(r, "mode", b->a_mode);
    cJSON_AddNumberToObject(r, "field", b->a_field);
    cJSON_AddNumberToObject(r, "value", (double)v);
    char *s = cJSON_PrintUnformatted(r);
    if (s) {
        hmi_can_enqueue_cmd(s);
        cJSON_free(s);
    }
    cJSON_Delete(r);
}

static void on_setpoint_applied(float v, void *ud)
{
    int idx = (int)(intptr_t)ud;
    if (idx < 0 || idx >= s_count) return;
    block_t *b = &s_blocks[idx];
    send_setpoint(b, v);
    char buf[SCHEME_SHOWN_MAX];
    snprintf(buf, sizeof(buf), "%.*f%s", b->a_dec, (double)v, b->a_suffix);
    lv_label_set_text(b->lbl, buf);
    snprintf(b->shown, sizeof(b->shown), "%s", buf);
}

static void on_confirm(lv_event_t *e)
{
    lv_obj_t *mb = lv_event_get_current_target(e);
    lv_obj_t *btnm = lv_msgbox_get_btns(mb);
    if (btnm && lv_btnmatrix_get_selected_btn(btnm) == 0 && s_pending >= 0 &&
        s_pending < s_count)
        send_actuator(&s_blocks[s_pending]);
    s_pending = -1;
    lv_msgbox_close(mb);
}

static void ask_confirm(int idx)
{
    static const char *btns[] = {"Да", "Нет", ""};
    const block_t *b = &s_blocks[idx];
    char text[96];
    snprintf(text, sizeof(text), "Подать команду на канал %d на %d мс?",
             b->a_channel, b->a_ms > 0 ? b->a_ms : 3000);
    s_pending = idx;
    lv_obj_t *mb = lv_msgbox_create(NULL, "Проверка канала", text, btns, true);
    if (!mb) {
        s_pending = -1;
        return;
    }
    lv_obj_add_event_cb(mb, on_confirm, LV_EVENT_VALUE_CHANGED, NULL);
}

static void block_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_count) return;
    block_t *b = &s_blocks[idx];
    switch (b->act) {
    case ACT_CMD:
        send_cmd(b);
        break;
    case ACT_PARAM_EDIT:
        if (b->a_field < 0) break;
        ui_fut_edit_value(b->a_suffix[0] ? b->a_suffix : "Уставка", 0.0f,
                          b->a_min, b->a_max, b->a_dec, "", on_setpoint_applied,
                          (void *)(intptr_t)idx);
        break;
    case ACT_ACTUATOR:
        if (b->a_confirm) ask_confirm(idx);
        else send_actuator(b);
        break;
    case ACT_NONE:
    default:
        break;
    }
}

/* -------------------------------------------------------------- обновление */

static bool read_value(const block_t *b, float *out)
{
    if (b->src == SRC_MODE_FIELD)
        return hmi_can_read_mode_field(b->src_mode, b->src_field, out) == ESP_OK;
    if (b->src == SRC_PARAM)
        return hmi_can_read_param(b->src_index, out) == ESP_OK;
    return false;
}

static void scheme_tick(lv_timer_t *t)
{
    (void)t;
    for (int k = 0; k < s_count; k++) {
        s_cursor = (s_cursor + 1) % s_count;
        block_t *b = &s_blocks[s_cursor];
        if (b->kind != B_VALUE || !b->lbl || b->src == SRC_NONE) continue;
        float v = 0;
        if (!read_value(b, &v)) continue;
        char buf[SCHEME_SHOWN_MAX];
        snprintf(buf, sizeof(buf), "%.*f%s", b->decimals, (double)v, b->suffix);
        if (strcmp(buf, b->shown) != 0) {
            snprintf(b->shown, sizeof(b->shown), "%s", buf);
            lv_label_set_text(b->lbl, b->shown);
        }
        return; /* одно чтение за тик, чтобы не грузить CAN */
    }
}

static void on_root_deleted(lv_event_t *e)
{
    (void)e;
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    s_root = NULL;
    s_count = 0;
    s_cursor = 0;
    s_pending = -1;
}

/* ------------------------------------------------------------------ блоки */

static bool parse_bind(block_t *b, const cJSON *bd)
{
    b->src = SRC_NONE;
    b->src_mode = 0;
    b->src_field = -1;
    b->src_index = -1;
    if (!cJSON_IsObject(bd)) return false;
    char src[16];
    arg_str(bd, "source", src, sizeof(src));
    if (strcmp(src, "mode_field") == 0) {
        b->src = SRC_MODE_FIELD;
        b->src_mode = arg_int(bd, "mode", 0);
        b->src_field = arg_int(bd, "field", -1);
        return b->src_field >= 0;
    }
    if (strcmp(src, "param") == 0) {
        b->src = SRC_PARAM;
        b->src_index = arg_int(bd, "index", -1);
        return b->src_index >= 0;
    }
    return false;
}

static void parse_action(block_t *b, const cJSON *ac)
{
    b->act = ACT_NONE;
    b->a_mode = SCHEME_ARG_NONE;
    b->a_field = SCHEME_ARG_NONE;
    b->a_value = SCHEME_ARG_NONE;
    b->a_channel = SCHEME_ARG_NONE;
    b->a_ms = SCHEME_ARG_NONE;
    b->a_min = 0;
    b->a_max = 100;
    b->a_dec = 1;
    b->a_confirm = true;
    b->cmd[0] = 0;
    b->a_suffix[0] = 0;
    if (!cJSON_IsObject(ac)) return;

    char type[16];
    arg_str(ac, "type", type, sizeof(type));
    b->a_min = (float)arg_num(ac, "min", 0);
    b->a_max = (float)arg_num(ac, "max", 100);
    b->a_dec = arg_int(ac, "decimals", 1);
    arg_str(ac, "suffix", b->a_suffix, sizeof(b->a_suffix));
    b->a_confirm = arg_bool(ac, "confirm", true);

    if (strcmp(type, "cmd") == 0) {
        b->act = ACT_CMD;
        b->cmd[0] = 0;
        arg_str(ac, "cmd", b->cmd, sizeof(b->cmd));
        b->a_mode = arg_int(ac, "mode", SCHEME_ARG_NONE);
        b->a_field = arg_int(ac, "field", SCHEME_ARG_NONE);
        b->a_value = arg_int(ac, "value", SCHEME_ARG_NONE);
        b->a_channel = arg_int(ac, "channel", SCHEME_ARG_NONE);
        b->a_ms = arg_int(ac, "ms", SCHEME_ARG_NONE);
    } else if (strcmp(type, "param_edit") == 0) {
        b->act = ACT_PARAM_EDIT;
        b->a_mode = arg_int(ac, "mode", 0);
        b->a_field = arg_int(ac, "field", -1);
    } else if (strcmp(type, "actuator") == 0) {
        b->act = ACT_ACTUATOR;
        b->a_channel = arg_int(ac, "channel", -1);
        b->a_ms = arg_int(ac, "ms", 3000);
    }
}

static bool add_block(const cJSON *b, int idx)
{
    char type[12];
    arg_str(b, "type", type, sizeof(type));
    block_t *blk = &s_blocks[idx];
    memset(blk, 0, sizeof(*blk));
    parse_action(blk, cJSON_GetObjectItemCaseSensitive(b, "action"));
    parse_bind(blk, cJSON_GetObjectItemCaseSensitive(b, "bind"));

    if (strcmp(type, "panel") == 0) {
        blk->kind = B_PANEL;
        blk->obj = make_panel(b);
    } else if (strcmp(type, "button") == 0) {
        char text[64];
        arg_str(b, "text", text, sizeof(text));
        lv_obj_t *btn = lv_btn_create(s_root);
        if (!btn) return false;
        blk->kind = B_BUTTON;
        place(btn, b);
        lv_obj_set_style_radius(btn, arg_int(b, "radius", 10), 0);
        lv_obj_set_style_bg_color(btn, arg_color(b, "color", DT_COLOR_HMI_SURFACE), 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, arg_color(b, "border", DT_COLOR_HMI_BORDER_MUTED), 0);
        blk->lbl = make_label(btn, b, text, DT_COLOR_HMI_TEXT);
        if (blk->lbl) lv_obj_center(blk->lbl);
        make_clickable(btn, idx);
        blk->obj = btn;
    } else if (strcmp(type, "value") == 0) {
        char text[64];
        arg_str(b, "text", text, sizeof(text));
        blk->kind = B_VALUE;
        blk->decimals = arg_int(b, "decimals", 1);
        arg_str(b, "suffix", blk->suffix, sizeof(blk->suffix));
        blk->lbl = make_label(s_root, b, text[0] ? text : "—", DT_COLOR_HMI_TEXT);
        if (!blk->lbl) return false;
        place(blk->lbl, b);
        blk->obj = blk->lbl;
        if (blk->act != ACT_NONE) make_clickable(blk->lbl, idx);
    } else if (strcmp(type, "image") == 0) {
        blk->kind = B_IMAGE;
        if (!make_image(b, blk)) return false;
        if (blk->act != ACT_NONE) make_clickable(blk->obj, idx);
    } else if (strcmp(type, "text") == 0) {
        char text[96];
        arg_str(b, "text", text, sizeof(text));
        blk->kind = B_TEXT;
        blk->lbl = make_label(s_root, b, text, DT_COLOR_HMI_TEXT_MUTED);
        if (!blk->lbl) return false;
        place(blk->lbl, b);
        blk->obj = blk->lbl;
        if (blk->act != ACT_NONE) make_clickable(blk->lbl, idx);
    } else {
        ESP_LOGW(TAG, "block %d: unknown type '%s'", idx, type);
        return false;
    }
    return blk->obj != NULL;
}

/* -------------------------------------------------------------------- API */

void ui_scheme_clear(void)
{
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
    if (s_root) {
        lv_obj_t *r = s_root;
        s_root = NULL;
        lv_obj_del(r);
    }
    s_count = 0;
    s_cursor = 0;
    s_pending = -1;
}

int ui_scheme_block_count(void)
{
    return s_count;
}

lv_obj_t *ui_scheme_build(lv_obj_t *parent, const char *json, size_t len)
{
    if (!parent || !json || len == 0) return NULL;
    ui_scheme_clear();

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        ESP_LOGW(TAG, "JSON parse error");
        return NULL;
    }

    s_root = lv_obj_create(parent);
    if (!s_root) {
        cJSON_Delete(root);
        return NULL;
    }
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_clear_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_style_radius(s_root, 0, 0);
    lv_obj_set_style_bg_color(s_root, arg_color(root, "background", DT_COLOR_HMI_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_root, on_root_deleted, LV_EVENT_DELETE, NULL);

    const cJSON *blocks = cJSON_GetObjectItemCaseSensitive(root, "blocks");
    const cJSON *b = NULL;
    cJSON_ArrayForEach(b, blocks) {
        if (s_count >= SCHEME_MAX_BLOCKS) {
            ESP_LOGW(TAG, "too many blocks, limit %d", SCHEME_MAX_BLOCKS);
            break;
        }
        if (add_block(b, s_count)) s_count++;
    }
    cJSON_Delete(root);

    if (s_count > 0) s_timer = lv_timer_create(scheme_tick, SCHEME_TICK_MS, NULL);
    ESP_LOGI(TAG, "scheme loaded: %d blocks", s_count);
    return s_root;
}

lv_obj_t *ui_scheme_build_file(lv_obj_t *parent, const char *path)
{
    if (!path) return NULL;
    char *buf = malloc(SCHEME_MAX_FILE);
    if (!buf) return NULL;
    size_t n = hmi_storage_read_file(path, buf, SCHEME_MAX_FILE - 1);
    lv_obj_t *r = NULL;
    if (n > 0) {
        buf[n] = 0;
        r = ui_scheme_build(parent, buf, n);
    } else {
        ESP_LOGW(TAG, "cannot read %s", path);
    }
    free(buf);
    return r;
}
