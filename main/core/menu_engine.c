#include "menu_engine.h"
#include "sdkconfig.h"
#include "menu_tree.h"
#include "events.h"
#include "flags.h"
#include "nvs.h"
#include <string.h>

static nvs_handle_t g_nvs;
static bool s_nvs_ok = false;

// NVS-пространство "menu" нужно только для ключей, которых нет в flags.
// В headless-сборке menu_engine_init() не вызывается (нет LVGL-меню), поэтому
// дескриптор открывается лениво — иначе nvs_* работали бы с handle=0.
static void ensure_nvs(void) {
    if (s_nvs_ok) return;
    s_nvs_ok = (nvs_open("menu", NVS_READWRITE, &g_nvs) == ESP_OK);
}

static int collect_toggles(const menu_item_t *node, const menu_item_t **out, int max, int n) {
    for (uint16_t i = 0; i < node->children_count && n < max; i++) {
        const menu_item_t *c = &node->children[i];
        if (c->type == MENU_ITEM_TOGGLE && c->nvs_key) out[n++] = c;
        if (c->children_count) n = collect_toggles(c, out, max, n);
    }
    return n;
}

int menu_engine_list_toggles(const menu_item_t **out, int max) {
    return collect_toggles(&MENU_ROOT, out, max, 0);
}

static const menu_item_t *find_in(const menu_item_t *node, const char *key) {
    for (uint16_t i = 0; i < node->children_count; i++) {
        const menu_item_t *c = &node->children[i];
        if (c->type == MENU_ITEM_TOGGLE && c->nvs_key && strcmp(c->nvs_key, key) == 0) return c;
        if (c->children_count) {
            const menu_item_t *f = find_in(c, key);
            if (f) return f;
        }
    }
    return NULL;
}

const menu_item_t *menu_engine_find_toggle(const char *key) {
    return key ? find_in(&MENU_ROOT, key) : NULL;
}

bool menu_engine_toggle_get(const char *key, uint8_t *value) {
    if (!key || !value) return false;
    // Для «настоящих» флагов источник истины — flags (там же дефолты).
    // menu NVS использовался только как хранилище, из-за чего GET показывал 0
    // для всех флагов, включённых по умолчанию.
    if (flags_key_exists(key)) {
        *value = flags_get_by_key(key) ? 1 : 0;
        return true;
    }
    ensure_nvs();
    uint8_t v = 0;
    if (!s_nvs_ok || nvs_get_u8(g_nvs, key, &v) != ESP_OK) v = 0;
    *value = v ? 1 : 0;
    return true;
}

bool menu_engine_toggle_set(const char *key, uint8_t value) {
    if (!key) return false;
    if (flags_key_exists(key)) {
        flags_set_by_key(key, value != 0);
        return true;
    }
    ensure_nvs();
    if (!s_nvs_ok) return false;
    uint8_t v = value ? 1 : 0;
    if (nvs_set_u8(g_nvs, key, v) != ESP_OK) return false;
    nvs_commit(g_nvs);
    flags_set_by_key(key, v);
    events_log(EVENT_USER_ACTION, "TOGGLE %s=%d", key, v);
    return true;
}



void menu_engine_init(menu_ctx_t *ctx, const menu_item_t *root, void *user_ctx) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->root = root;
    ctx->user_ctx = user_ctx;
    ctx->current_parent = root;
    ensure_nvs();
}

void menu_engine_open(menu_ctx_t *ctx, const menu_item_t *p) {
    if (ctx->depth < 16) ctx->stack[ctx->depth++] = ctx->current_parent;
    ctx->current_parent = p;
}

void menu_engine_back(menu_ctx_t *ctx) {
    if (ctx->depth > 0) ctx->current_parent = ctx->stack[--ctx->depth];
}
