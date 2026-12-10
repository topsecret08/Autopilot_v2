/*
 * Справка и калькуляторы читают контент с SD-карты.
 *
 *   /sdcard/help  — статьи (индекс + читалка с прокруткой), файлы NN_name.md;
 *   /sdcard/calc  — калькуляторы (inputs/outputs/formula), файлы NAME.json.
 *
 * Формулы из JSON считаются маленьким рекурсивным парсером
 * (+ - * / скобки, переменные = входы, table_lookup(t) — таблица
 * «крепость по температуре пара»). Никакого исполняемого кода с карты
 * не запускается: поддерживается только арифметика.
 */

#include "ui_docs.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "hmi_storage.h"
#include "ui_fonts.h"
#include "ui_futuristic.h"
#include "ui_gestures.h"
#include "ui_layout.h"
#include "ui_metrics.h"
#include "ui_nav.h"

#define HELP_MAX   96
#define CALC_MAX   16
#define CALC_BODY  8

/* ------------------------------------------------------------------ каркас */

static lv_obj_t *docs_screen(const char *title, const char *stage)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(scr, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(scr, UI_L_GAP, 0);
    /* Фон экрана из макета: тёмный градиент сверху вниз. */
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_HMI_BG_DEEP), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(UI_HMI_BG_TOP), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    ui_fut_header(scr, title ? title : "", stage ? stage : "");
    return scr;
}

static lv_obj_t *docs_body(lv_obj_t *scr, bool scroll)
{
    lv_obj_t *body = lv_obj_create(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_style_pad_gap(body, 6, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    if (scroll) {
        lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(body, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    } else {
        lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    }
    return body;
}

/* Ряд сетки для карточек (2 колонки). */
static lv_obj_t *docs_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, UI_L_GAP, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

/* Правая панель с прокруткой: статья или список файлов. */
static lv_obj_t *docs_content(lv_obj_t *parent)
{
    lv_obj_t *c = ui_fut_panel(parent);
    lv_obj_set_flex_grow(c, 1);
    lv_obj_set_height(c, LV_PCT(100));
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(c, 8, 0);
    lv_obj_set_style_pad_gap(c, 6, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_AUTO);
    return c;
}

static void docs_nav_cb(lv_event_t *e)
{
    ui_gen_screen_t target =
        (ui_gen_screen_t)(intptr_t)lv_event_get_user_data(e);
    ui_nav_show((ui_target_t){ UI_TARGET_GEN, (uint16_t)target });
}

/* Левая колонка справки, как .hnav в макете: пункты дерева с подсветкой. */
static void help_nav(lv_obj_t *parent, ui_gen_screen_t id)
{
    lv_obj_t *nav = ui_fut_panel(parent);
    lv_obj_set_size(nav, 220, LV_PCT(100));
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(nav, 8, 0);
    lv_obj_set_style_pad_gap(nav, 6, 0);
    lv_obj_clear_flag(nav, LV_OBJ_FLAG_SCROLLABLE);

    int n = ui_gen_child_count(UI_GEN_HELP);
    for (int i = 0; i < n; i++) {
        ui_gen_screen_t ch = ui_gen_child(UI_GEN_HELP, i);
        bool on = (ch == id);
        lv_obj_t *row = on ? ui_fut_panel_active(nav) : ui_fut_panel(nav);
        lv_obj_set_size(row, LV_PCT(100), 40);
        lv_obj_set_style_pad_all(row, 8, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, docs_nav_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)ch);
        lv_obj_t *l = ui_fut_label(row, ui_gen_title(ch), &cyr_16,
                                   on ? lv_color_hex(UI_WHITE)
                                      : lv_color_hex(UI_MUTED_BLUE));
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_center(l);
    }
}

/* Экран-сообщение вместо заглушки про телеметрию. */
static lv_obj_t *docs_message(const char *title, const char *line1,
                              const char *line2)
{
    lv_obj_t *scr = docs_screen(title, "SD");
    lv_obj_t *body = docs_body(scr, false);

    lv_obj_t *card = ui_fut_panel(body);
    lv_obj_set_width(card, LV_PCT(100));
    lv_obj_set_flex_grow(card, 1);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(card, 16, 0);
    lv_obj_set_style_pad_gap(card, 10, 0);

    ui_fut_label(card, line1 ? line1 : "Нет данных", &cyr_20,
                 lv_color_hex(UI_WHITE));
    if (line2 && line2[0]) {
        lv_obj_t *l = ui_fut_label(card, line2, &cyr_16,
                                   lv_color_hex(UI_MUTED_BLUE));
        lv_obj_set_width(l, LV_PCT(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }
    return scr;
}

/* ------------------------------------------------------------------- текст */

static void md_to_text(const char *src, char *dst, size_t cap)
{
    size_t o = 0;
    const char *p = src;

    while (*p && o + 2 < cap) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        const char *line = p;
        size_t l = len;

        while (l && (line[l - 1] == '\r' || line[l - 1] == ' ')) l--;

        /* Горизонтальные линии разметки не нужны. */
        if (l >= 3 && line[0] == '-' && line[1] == '-' && line[2] == '-') {
            p = eol ? eol + 1 : p + len;
            continue;
        }

        size_t h = 0;
        while (h < l && line[h] == '#') h++;
        if (h) {
            line += h;
            l -= h;
            while (l && line[0] == ' ') { line++; l--; }
        }

        if (l >= 2 && line[0] == '-' && line[1] == ' ') {
            if (o + 3 < cap) { dst[o++] = '*'; dst[o++] = ' '; }
            line += 2;
            l -= 2;
        }

        for (size_t i = 0; i < l && o + 2 < cap; i++) {
            char c = line[i];
            if (c == '*' && i + 1 < l && line[i + 1] == '*') { i++; continue; }
            if (c == '`') continue;
            dst[o++] = c;
        }
        if (o + 1 < cap) dst[o++] = '\n';

        p = eol ? eol + 1 : p + len;
    }
    dst[o] = '\0';
}

/* Читалка статьи поверх текущего экрана (слоем выше). */
static void reader_close_cb(lv_event_t *e)
{
    lv_obj_t *ov = (lv_obj_t *)lv_event_get_user_data(e);
    if (ov) lv_obj_del(ov);
}

static void reader_gesture_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    if (!indev) return;
    if (lv_indev_get_gesture_dir(indev) != LV_DIR_RIGHT) return;
    lv_indev_wait_release(indev);
    reader_close_cb(e);
}

static void open_article(const char *file, const char *title)
{
    char path[160];
    snprintf(path, sizeof(path), HMI_SD_MOUNT_POINT "/help/%s", file);

    char *raw = malloc(9001);
    char *txt = malloc(9001);
    if (!raw || !txt) {
        free(raw);
        free(txt);
        return;
    }
    size_t n = hmi_storage_read_file(path, raw, 9001);
    if (n == 0) {
        free(raw);
        free(txt);
        return;
    }
    md_to_text(raw, txt, 9001);
    free(raw);

    lv_obj_t *ov = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ov, UI_L_SCR_W, UI_L_SCR_H);
    lv_obj_set_pos(ov, 0, 0);
    lv_obj_set_style_bg_color(ov, lv_color_hex(UI_HMI_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ov, 0, 0);
    lv_obj_set_style_radius(ov, 0, 0);
    lv_obj_set_style_pad_all(ov, UI_L_PAD, 0);
    lv_obj_set_style_pad_gap(ov, UI_L_GAP, 0);
    lv_obj_set_flex_flow(ov, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *head = lv_obj_create(ov);
    lv_obj_set_width(head, LV_PCT(100));
    lv_obj_set_height(head, 56);
    lv_obj_set_style_bg_opa(head, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = ui_fut_label(head, title ? title : file, &cyr_20,
                               lv_color_hex(UI_WHITE));
    lv_obj_set_flex_grow(t, 1);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

    lv_obj_t *close = lv_label_create(head);
    lv_label_set_text(close, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_font(close, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(close, lv_color_hex(UI_MUTED_BLUE), 0);
    lv_obj_add_flag(close, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(close, reader_close_cb, LV_EVENT_CLICKED, ov);

    lv_obj_t *scroll = lv_obj_create(ov);
    lv_obj_set_width(scroll, LV_PCT(100));
    lv_obj_set_flex_grow(scroll, 1);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(scroll, 0, 0);
    lv_obj_set_style_pad_all(scroll, 6, 0);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_AUTO);

    lv_obj_t *body = ui_fut_label(scroll, txt, &cyr_16,
                                  lv_color_hex(UI_WHITE));
    lv_obj_set_width(body, LV_PCT(100));
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    free(txt);

    lv_obj_add_event_cb(ov, reader_gesture_cb, LV_EVENT_GESTURE, ov);
    ui_gestures_enable_bubbling(ov);
}

/* --------------------------------------------------------------- справка */

static bool ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s);
    size_t m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* "03_safety.md" -> "safety" (номер уже задаёт порядок). */
static void help_display_name(const char *file, char *out, size_t cap)
{
    const char *p = file;
    while (isdigit((unsigned char)*p)) p++;
    if (*p == '_' || *p == '-') p++;

    size_t n = 0;
    while (p[n] && !(p[n] == '.' && ends_with(p + n, ".md")) && n + 1 < cap) {
        out[n] = (p[n] == '_') ? ' ' : p[n];
        n++;
    }
    out[n] = '\0';
}

static void help_row_cb(lv_event_t *e)
{
    const char *file = (const char *)lv_event_get_user_data(e);
    char title[64];
    help_display_name(file, title, sizeof(title));
    open_article(file, title);
}

static lv_obj_t *help_index(ui_gen_screen_t id)
{
    static char files[HELP_MAX][64];
    static char raw[HELP_MAX][64];
    int n = 0;

    int total = hmi_storage_list_dir(HMI_SD_MOUNT_POINT "/help", raw, HELP_MAX);
    for (int i = 0; i < total; i++) {
        if (raw[i][0] == '.') continue;
        if (!ends_with(raw[i], ".md")) continue;
        if (strcmp(raw[i], "README.mini.md") == 0) continue;
        snprintf(files[n], sizeof(files[0]), "%.*s",
                 (int)sizeof(files[0]) - 1, raw[i]);
        n++;
    }
    qsort(files, (size_t)n, sizeof(files[0]), cmp_names);

    char stage[48];
    snprintf(stage, sizeof(stage), "СПРАВКА · SD · %d", n);
    lv_obj_t *scr = docs_screen(ui_gen_title(id), stage);
    lv_obj_t *body = docs_body(scr, false);
    /* Двухколоночная справка из макета: навигация слева, статьи справа. */
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(body, UI_L_GAP, 0);
    help_nav(body, id);
    lv_obj_t *content = docs_content(body);

    if (n == 0) {
        ui_fut_label(content, "На SD-карте нет папки /help", &cyr_18,
                     lv_color_hex(UI_WHITE));
        ui_fut_label(content, "Запишите карту через generate_sdcard.py",
                     &cyr_16, lv_color_hex(UI_MUTED_BLUE));
        return scr;
    }

    for (int i = 0; i < n; i++) {
        lv_obj_t *row = ui_fut_panel(content);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 52);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(row, 10, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, help_row_cb, LV_EVENT_CLICKED, files[i]);

        char title[64];
        help_display_name(files[i], title, sizeof(title));

        lv_obj_t *l = ui_fut_label(row, title, &cyr_18,
                                   lv_color_hex(UI_WHITE));
        lv_obj_set_flex_grow(l, 1);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);

        ui_fut_label(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_18,
                     lv_color_hex(UI_NEON_CYAN));
    }
    return scr;
}

static const char *article_file(ui_gen_screen_t id)
{
    switch (id) {
    case UI_GEN_HELP_SAFETY:   return "03_safety.md";
    case UI_GEN_HELP_GLOSSARY: return "85_glossary.md";
    case UI_GEN_HELP_ABOUT:    return "01_intro.md";
    default:                   return NULL;
    }
}

static lv_obj_t *article_screen(ui_gen_screen_t id, const char *file)
{
    char path[160];
    snprintf(path, sizeof(path), HMI_SD_MOUNT_POINT "/help/%s", file);

    lv_obj_t *scr = docs_screen(ui_gen_title(id), "СПРАВКА · SD");
    lv_obj_t *body = docs_body(scr, false);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(body, UI_L_GAP, 0);
    help_nav(body, id);
    lv_obj_t *content = docs_content(body);

    char *raw = malloc(9001);
    if (!raw) return scr;

    size_t n = hmi_storage_read_file(path, raw, 9001);
    if (n == 0) {
        free(raw);
        ui_fut_label(content, "Статья не найдена на SD-карте", &cyr_18,
                     lv_color_hex(UI_WHITE));
        ui_fut_label(content, path, &cyr_16, lv_color_hex(UI_MUTED_BLUE));
        return scr;
    }

    char *txt = malloc(9001);
    if (!txt) {
        free(raw);
        return scr;
    }
    md_to_text(raw, txt, 9001);
    free(raw);

    lv_obj_t *l = ui_fut_label(content, txt, &cyr_16, lv_color_hex(UI_WHITE));
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    free(txt);
    return scr;
}

lv_obj_t *ui_docs_help_create(ui_gen_screen_t id)
{
    const char *file = article_file(id);
    if (file) return article_screen(id, file);
    return help_index(id);
}

/* ---------------------------------------------------------- калькуляторы */

typedef struct {
    char name[20];
    char label[40];
    char unit[12];
    float value;
    float min;
    float max;
    int dec;
} calc_input_t;

typedef struct {
    char formula[72];
    char unit[12];
    lv_obj_t *lbl;
} calc_output_t;

static calc_input_t s_in[CALC_BODY];
static int s_in_n;
static calc_output_t s_out[CALC_BODY];
static int s_out_n;

static cJSON *s_doc;
static lv_obj_t *s_owner;

static void calc_delete_cb(lv_event_t *e);

static char s_calc_files[CALC_MAX][64];
static char s_calc_titles[CALC_MAX][64];
static int s_calc_n = -1;

static bool read_json(const char *file, cJSON **out)
{
    char path[160];
    snprintf(path, sizeof(path), HMI_SD_MOUNT_POINT "/calc/%s", file);

    char *buf = malloc(4096);
    if (!buf) return false;
    size_t n = hmi_storage_read_file(path, buf, 4096);
    cJSON *doc = (n > 0) ? cJSON_Parse(buf) : NULL;
    free(buf);
    *out = doc;
    return doc != NULL;
}

static void calc_scan(void)
{
    if (s_calc_n >= 0) return;
    s_calc_n = 0;

    static char names[CALC_MAX][64];
    int n = hmi_storage_list_dir(HMI_SD_MOUNT_POINT "/calc", names, CALC_MAX);
    for (int i = 0; i < n && s_calc_n < CALC_MAX; i++) {
        if (names[i][0] == '.' || !ends_with(names[i], ".json")) continue;
        snprintf(s_calc_files[s_calc_n], sizeof(s_calc_files[0]), "%.*s",
                 (int)sizeof(s_calc_files[0]) - 1, names[i]);

        cJSON *doc = NULL;
        const char *title = NULL;
        if (read_json(names[i], &doc)) {
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(doc, "title");
            if (cJSON_IsString(t) && t->valuestring) title = t->valuestring;
        }
        if (title) {
            snprintf(s_calc_titles[s_calc_n], sizeof(s_calc_titles[0]), "%.*s",
                     (int)sizeof(s_calc_titles[0]) - 1, title);
        } else {
            size_t len = strlen(names[i]);
            snprintf(s_calc_titles[s_calc_n], sizeof(s_calc_titles[0]), "%.*s",
                     (int)(len - 5), names[i]);
        }
        if (doc) cJSON_Delete(doc);
        s_calc_n++;
    }
}

int ui_docs_calc_count(void)
{
    calc_scan();
    return s_calc_n;
}

const char *ui_docs_calc_title(int index)
{
    calc_scan();
    if (index < 0 || index >= s_calc_n) return "";
    return s_calc_titles[index];
}

/* ------------------------------------------------------- вычисление формул */

typedef struct {
    const char *p;
    bool ok;
} expr_t;

static float ex_sum(expr_t *e);

static void ex_ws(expr_t *e)
{
    while (*e->p == ' ' || *e->p == '\t') e->p++;
}

static float table_lookup(float t)
{
    static const float temp[] = { 78.f, 80.f, 82.f, 84.f, 86.f, 88.f,
                                  90.f, 92.f, 94.f, 96.f, 98.f, 100.f };
    static const float abv[]  = { 95.f, 87.f, 79.f, 71.f, 63.f, 55.f,
                                  47.f, 40.f, 33.f, 26.f, 18.f, 0.f };
    const int n = (int)(sizeof(temp) / sizeof(temp[0]));

    if (t <= temp[0]) return abv[0];
    if (t >= temp[n - 1]) return abv[n - 1];
    for (int i = 1; i < n; i++) {
        if (t <= temp[i]) {
            float k = (t - temp[i - 1]) / (temp[i] - temp[i - 1]);
            return abv[i - 1] + k * (abv[i] - abv[i - 1]);
        }
    }
    return abv[n - 1];
}

static float ex_atom(expr_t *e)
{
    ex_ws(e);

    if (*e->p == '(') {
        e->p++;
        float v = ex_sum(e);
        ex_ws(e);
        if (*e->p == ')') e->p++;
        else e->ok = false;
        return v;
    }

    if (*e->p == '-' || *e->p == '+') {
        char op = *e->p++;
        float v = ex_atom(e);
        return (op == '-') ? -v : v;
    }

    if (isalpha((unsigned char)*e->p) || *e->p == '_') {
        char id[24];
        int n = 0;
        while ((isalnum((unsigned char)*e->p) || *e->p == '_') && n < 23) {
            id[n++] = *e->p++;
        }
        id[n] = '\0';
        ex_ws(e);

        if (*e->p == '(') {
            e->p++;
            float arg = ex_sum(e);
            ex_ws(e);
            if (*e->p == ')') e->p++;
            else e->ok = false;
            if (strcmp(id, "table_lookup") == 0) return table_lookup(arg);
            e->ok = false;
            return 0.f;
        }

        for (int i = 0; i < s_in_n; i++) {
            if (strcmp(s_in[i].name, id) == 0) return s_in[i].value;
        }
        e->ok = false;
        return 0.f;
    }

    char *end = NULL;
    float v = strtof(e->p, &end);
    if (!end || end == e->p) {
        e->ok = false;
        return 0.f;
    }
    e->p = end;
    return v;
}

static float ex_mul(expr_t *e)
{
    float v = ex_atom(e);
    for (;;) {
        ex_ws(e);
        if (*e->p == '*') {
            e->p++;
            v *= ex_atom(e);
        } else if (*e->p == '/') {
            e->p++;
            float d = ex_atom(e);
            v = (d != 0.f) ? v / d : 0.f;
        } else {
            return v;
        }
    }
}

static float ex_sum(expr_t *e)
{
    float v = ex_mul(e);
    for (;;) {
        ex_ws(e);
        if (*e->p == '+') {
            e->p++;
            v += ex_mul(e);
        } else if (*e->p == '-') {
            e->p++;
            v -= ex_mul(e);
        } else {
            return v;
        }
    }
}

static bool eval_formula(const char *formula, float *out)
{
    expr_t e = { formula, true };
    float v = ex_sum(&e);
    ex_ws(&e);
    if (!e.ok || *e.p != '\0') return false;
    *out = v;
    return true;
}

static void calc_recalc(void)
{
    for (int i = 0; i < s_out_n; i++) {
        if (!s_out[i].lbl) continue;
        float v = 0.f;
        char buf[40];
        if (eval_formula(s_out[i].formula, &v)) {
            if (s_out[i].unit[0]) {
                snprintf(buf, sizeof(buf), "%.2f %s", (double)v, s_out[i].unit);
            } else {
                snprintf(buf, sizeof(buf), "%.2f", (double)v);
            }
        } else {
            snprintf(buf, sizeof(buf), "—");
        }
        lv_label_set_text(s_out[i].lbl, buf);
    }
}

static void on_input_applied(float v, void *ud)
{
    int i = (int)(intptr_t)ud;
    if (i < 0 || i >= s_in_n) return;
    s_in[i].value = v;
    calc_recalc();
}

static void on_input_click(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= s_in_n) return;
    ui_fut_edit_value(s_in[i].label, s_in[i].value, s_in[i].min, s_in[i].max,
                      s_in[i].dec, s_in[i].unit, on_input_applied,
                      (void *)(intptr_t)i);
}

static int dec_for(float mn, float mx)
{
    float span = mx - mn;
    if (span >= 100.f) return 0;
    if (span >= 10.f) return 1;
    if (span >= 1.f) return 2;
    return 3;
}

static lv_obj_t *make_calc_row(lv_obj_t *parent, const char *caption,
                               lv_obj_t **value_out)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *cap = ui_fut_label(row, caption, &cyr_16,
                                 lv_color_hex(UI_MUTED_BLUE));
    lv_obj_set_flex_grow(cap, 1);
    lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);

    lv_obj_t *val = ui_fut_label(row, "—", &cyr_20,
                                 lv_color_hex(UI_NEON_CYAN));
    *value_out = val;
    return row;
}

static lv_obj_t *calc_screen(int index)
{
    calc_scan();
    if (index < 0 || index >= s_calc_n) {
        return docs_message("КАЛЬКУЛЯТОР", "Калькулятор не найден",
                            "Папка /calc пуста или SD-карта не вставлена");
    }

    const char *file = s_calc_files[index];

    /* Предыдущий документ мог остаться от другого калькулятора. */
    if (s_doc) {
        cJSON_Delete(s_doc);
        s_doc = NULL;
    }
    if (!read_json(file, &s_doc)) {
        return docs_message(s_calc_titles[index], "Не удалось прочитать JSON",
                            file);
    }

    s_in_n = 0;
    s_out_n = 0;

    const cJSON *inputs = cJSON_GetObjectItemCaseSensitive(s_doc, "inputs");
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, inputs) {
        if (s_in_n >= CALC_BODY) break;
        calc_input_t *in = &s_in[s_in_n];
        memset(in, 0, sizeof(*in));
        const cJSON *j;

        j = cJSON_GetObjectItemCaseSensitive(it, "n");
        if (cJSON_IsString(j)) snprintf(in->name, sizeof(in->name), "%s", j->valuestring);
        j = cJSON_GetObjectItemCaseSensitive(it, "label");
        if (cJSON_IsString(j)) {
            snprintf(in->label, sizeof(in->label), "%s", j->valuestring);
        } else {
            /* memcpy, а не snprintf: и приёмник, и источник лежат в s_in,
             * и компилятор справедливо ругается на restrict-перекрытие. */
            size_t nl = strlen(in->name);
            if (nl >= sizeof(in->label)) nl = sizeof(in->label) - 1;
            memcpy(in->label, in->name, nl);
            in->label[nl] = '\0';
        }
        j = cJSON_GetObjectItemCaseSensitive(it, "unit");
        if (cJSON_IsString(j)) snprintf(in->unit, sizeof(in->unit), "%s", j->valuestring);

        in->min = 0.f;
        in->max = 1000.f;
        in->value = 0.f;
        j = cJSON_GetObjectItemCaseSensitive(it, "min");
        if (cJSON_IsNumber(j)) in->min = (float)j->valuedouble;
        j = cJSON_GetObjectItemCaseSensitive(it, "max");
        if (cJSON_IsNumber(j)) in->max = (float)j->valuedouble;
        j = cJSON_GetObjectItemCaseSensitive(it, "def");
        if (cJSON_IsNumber(j)) in->value = (float)j->valuedouble;
        if (in->value < in->min) in->value = in->min;
        if (in->value > in->max) in->value = in->max;
        in->dec = dec_for(in->min, in->max);
        s_in_n++;
    }

    const cJSON *outputs = cJSON_GetObjectItemCaseSensitive(s_doc, "outputs");
    cJSON_ArrayForEach(it, outputs) {
        if (s_out_n >= CALC_BODY) break;
        calc_output_t *out = &s_out[s_out_n];
        memset(out, 0, sizeof(*out));
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(it, "formula");
        if (cJSON_IsString(j)) snprintf(out->formula, sizeof(out->formula), "%s", j->valuestring);
        j = cJSON_GetObjectItemCaseSensitive(it, "unit");
        if (cJSON_IsString(j)) snprintf(out->unit, sizeof(out->unit), "%s", j->valuestring);
        s_out_n++;
    }

    lv_obj_t *scr = docs_screen(s_calc_titles[index], "КАЛЬКУЛЯТОР · SD");
    lv_obj_t *body = docs_body(scr, false);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(body, UI_L_GAP, 0);

    lv_obj_t *left = ui_fut_panel(body);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_height(left, LV_PCT(100));
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(left, 10, 0);
    lv_obj_set_style_pad_gap(left, 4, 0);
    ui_fut_label(left, "ВХОД", &cyr_16, lv_color_hex(UI_MUTED_BLUE));

    for (int i = 0; i < s_in_n; i++) {
        lv_obj_t *val = NULL;
        lv_obj_t *row = make_calc_row(left, s_in[i].label, &val);
        char buf[32];
        snprintf(buf, sizeof(buf), "%.*f %s", s_in[i].dec,
                 (double)s_in[i].value, s_in[i].unit);
        lv_label_set_text(val, buf);
        lv_obj_add_event_cb(row, on_input_click, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
    }

    lv_obj_t *right = ui_fut_panel(body);
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_height(right, LV_PCT(100));
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(right, 10, 0);
    lv_obj_set_style_pad_gap(right, 4, 0);
    ui_fut_label(right, "РЕЗУЛЬТАТ", &cyr_16, lv_color_hex(UI_MUTED_BLUE));

    for (int i = 0; i < s_out_n; i++) {
        lv_obj_t *val = NULL;
        const cJSON *outputs2 = cJSON_GetObjectItemCaseSensitive(s_doc, "outputs");
        const cJSON *item = cJSON_GetArrayItem(outputs2, i);
        const cJSON *jl = item ? cJSON_GetObjectItemCaseSensitive(item, "label") : NULL;
        const char *label = (jl && cJSON_IsString(jl)) ? jl->valuestring : "—";
        make_calc_row(right, label, &val);
        s_out[i].lbl = val;
    }

    s_owner = scr;
    lv_obj_add_event_cb(scr, calc_delete_cb, LV_EVENT_DELETE, NULL);
    calc_recalc();
    return scr;
}

/* Освобождение документа при удалении экрана калькулятора. */
static void calc_delete_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != s_owner) return;
    if (s_doc) {
        cJSON_Delete(s_doc);
        s_doc = NULL;
    }
    s_owner = NULL;
    s_in_n = 0;
    s_out_n = 0;
}

/* Переход к калькулятору из списка: через навигатор, чтобы работал «назад». */
static void calc_row_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_nav_show((ui_target_t){ UI_TARGET_CALC, (uint16_t)idx });
}

static lv_obj_t *calc_index(void)
{
    calc_scan();

    char stage[48];
    snprintf(stage, sizeof(stage), "КАЛЬКУЛЯТОРЫ · SD · %d", s_calc_n);
    lv_obj_t *scr = docs_screen("КАЛЬКУЛЯТОРЫ", stage);
    lv_obj_t *body = docs_body(scr, false);
    lv_obj_set_style_pad_gap(body, UI_L_GAP, 0);

    if (s_calc_n == 0) {
        ui_fut_label(body, "На SD-карте нет папки /calc", &cyr_18,
                     lv_color_hex(UI_WHITE));
        return scr;
    }

    /* Сетка 2x2 с карточками, как .calcs в макете. */
    const int cols = 2;
    int rows = (s_calc_n + cols - 1) / cols;
    for (int r = 0; r < rows; r++) {
        lv_obj_t *row = docs_row(body);
        for (int ci = 0; ci < cols; ci++) {
            int i = r * cols + ci;
            if (i >= s_calc_n) break;

            lv_obj_t *card = ui_fut_panel(row);
            lv_obj_set_flex_grow(card, 1);
            lv_obj_set_height(card, LV_PCT(100));
            lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_all(card, 10, 0);
            lv_obj_set_style_pad_gap(card, 4, 0);
            lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(card, calc_row_cb, LV_EVENT_CLICKED,
                                (void *)(intptr_t)i);

            lv_obj_t *cap = ui_fut_label(card, "КАЛЬКУЛЯТОР", &cyr_12,
                                         lv_color_hex(UI_MUTED_BLUE));
            lv_obj_set_width(cap, LV_PCT(100));
            lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);

            lv_obj_t *l = ui_fut_label(card, s_calc_titles[i], &cyr_18,
                                       lv_color_hex(UI_WHITE));
            lv_obj_set_width(l, LV_PCT(100));
            lv_obj_set_flex_grow(l, 1);
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);

            lv_obj_t *go = ui_fut_label(card, "ОТКРЫТЬ", &cyr_12,
                                        lv_color_hex(UI_NEON_CYAN));
            lv_obj_set_width(go, LV_PCT(100));
            lv_obj_set_style_text_align(go, LV_TEXT_ALIGN_RIGHT, 0);
        }
    }
    return scr;
}

/* Конвертер единиц: статическая справка, данных с SD не требует. */
static lv_obj_t *units_screen(void)
{
    static const struct { const char *from, *to; } rows[] = {
        {"1 л (объём)",        "0.264 gal (US)"},
        {"1 кг (масса)",       "2.205 lb"},
        {"°F",                 "°C · 9/5 + 32"},
        {"1 бар",              "100 кПа · 0.987 атм"},
        {"1 % об. (спирт)",    "2 proof (US)"},
        {"96 % об.",           "~ 92.8 % масс."},
    };

    lv_obj_t *scr = docs_screen("КОНВЕРТАЦИЯ ЕДИНИЦ", "СПРАВКА · SD");
    lv_obj_t *body = docs_body(scr, false);

    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        lv_obj_t *row = ui_fut_panel(body);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_flex_grow(row, 1);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(row, 8, 0);
        ui_fut_label(row, rows[i].from, &cyr_16, lv_color_hex(UI_MUTED_BLUE));
        ui_fut_label(row, rows[i].to, &cyr_18, lv_color_hex(UI_WHITE));
    }
    return scr;
}

static const char *calc_file_for(ui_gen_screen_t id)
{
    switch (id) {
    case UI_GEN_CALC_STRENGTH: return "dilution.json";
    case UI_GEN_CALC_TEMP:     return "pressure.json";
    case UI_GEN_CALC_FLOW:     return "gabriel.json";
    default:                   return NULL;
    }
}

static int calc_index_of(const char *file)
{
    calc_scan();
    for (int i = 0; i < s_calc_n; i++) {
        if (strcmp(s_calc_files[i], file) == 0) return i;
    }
    return -1;
}

lv_obj_t *ui_docs_calc_create(ui_gen_screen_t id)
{
    if (id == UI_GEN_CALCULATORS) return calc_index();
    if (id == UI_GEN_CALC_UNITS) return units_screen();

    const char *file = calc_file_for(id);
    if (!file) return calc_index();

    int idx = calc_index_of(file);
    if (idx < 0) {
        return docs_message(ui_gen_title(id), "Калькулятор не найден на SD",
                            file);
    }
    return calc_screen(idx);
}

lv_obj_t *ui_docs_calc_file_create(int index)
{
    return calc_screen(index);
}
