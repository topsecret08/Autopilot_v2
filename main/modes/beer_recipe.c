#include "beer_recipe.h"
#include "core/events.h"
#include "core/storage.h"
#include "cJSON.h"
#include "nvs.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include <dirent.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

/*
 * Рецепты занимают ~72 КБ (20 × 32 шага), поэтому держим их в PSRAM,
 * чтобы не переполнять статический DRAM (dram0_0_seg).
 */
static beer_recipe_t *s_recipes = NULL;
static int s_count = 0;
static int s_current_playing = -1;
static int s_current_step = 0;
// Слот в s_recipes, занимаемый последним рецептом с HMI (-1 — нет).
static int s_pending_slot = -1;

static beer_recipe_t* recipes_alloc(void) {
    if (!s_recipes) {
        s_recipes = heap_caps_calloc(BEER_MAX_RECIPES, sizeof(beer_recipe_t),
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_recipes) {
            s_recipes = calloc(BEER_MAX_RECIPES, sizeof(beer_recipe_t));
        }
    }
    return s_recipes;
}

static void recipes_dir_ensure(void) {
    if (storage_littlefs_ready()) mkdir(BEER_RECIPE_DIR, 0777);
}

bool beer_recipe_load_pending(int *out_idx) {
    if (out_idx) *out_idx = -1;
    if (!recipes_alloc()) return false;

    beer_recipe_t imported;
    if (!beer_recipe_import(BEER_PENDING_PATH, &imported)) return false;

    int slot;
    if (s_pending_slot >= 0 && s_pending_slot < s_count) {
        slot = s_pending_slot;  // заменить предыдущий рецепт с HMI
    } else if (s_count < BEER_MAX_RECIPES) {
        slot = s_count++;
    } else {
        return false;
    }
    s_recipes[slot] = imported;
    s_pending_slot = slot;
    if (out_idx) *out_idx = slot;
    events_log(EVENT_INFO, "Beer recipe from HMI loaded: slot=%d", slot);
    return true;
}

void beer_recipe_init(void) {
    if (!recipes_alloc()) {
        events_log(EVENT_ERROR, "Beer recipes: out of memory");
        return;
    }

    // Локальная SD контроллера отключена: пользовательские рецепты живут
    // в SPIFFS, а рецепты с HMI приходят через BEER_PENDING_PATH.
    recipes_dir_ensure();
    DIR *d = opendir(BEER_RECIPE_DIR);
    if (d) {
        const struct dirent *de;
        // Один слот оставляем под рецепт с HMI.
        while ((de = readdir(d)) != NULL && s_count < BEER_MAX_RECIPES - 1) {
            const char *name = de->d_name;
            if (!strstr(name, "beer_")) continue;
            size_t len = strlen(name);
            if (len < 6 || strcmp(name + len - 5, ".json") != 0) continue;
            char path[sizeof(BEER_RECIPE_DIR) + sizeof(de->d_name) + 1];
            int written = snprintf(path, sizeof(path), "%s/%s", BEER_RECIPE_DIR, name);
            if (written < 0 || (size_t)written >= sizeof(path)) continue;
            if (beer_recipe_import(path, &s_recipes[s_count])) s_count++;
        }
        closedir(d);
    }
    (void)beer_recipe_load_pending(NULL);
    events_log(EVENT_INFO, "Beer recipes loaded: %d (local + HMI)", s_count);
}

int beer_recipe_list(beer_recipe_t **out) {
    if (out) *out = s_recipes;
    return s_count;
}

beer_recipe_t* beer_recipe_new(void) {
    if (!recipes_alloc()) return NULL;
    if (s_count >= BEER_MAX_RECIPES) return NULL;
    beer_recipe_t *r = &s_recipes[s_count++];
    memset(r, 0, sizeof(*r));
    snprintf(r->name, sizeof(r->name), "Новый рецепт %d", s_count);
    r->batch_size_l = 20;
    r->created_ms = esp_timer_get_time() / 1000;
    return r;
}

beer_recipe_t* beer_recipe_get(int idx) {
    return (s_recipes && idx >= 0 && idx < s_count) ? &s_recipes[idx] : NULL;
}

bool beer_recipe_export(const beer_recipe_t *r, const char *path) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "name", r->name);
    cJSON_AddNumberToObject(root, "batch_l", r->batch_size_l);
    cJSON_AddNumberToObject(root, "og", r->og);
    cJSON_AddNumberToObject(root, "fg", r->fg);
    cJSON_AddNumberToObject(root, "ibu", r->ibu);
    cJSON_AddNumberToObject(root, "srm", r->srm);

    cJSON *steps = cJSON_CreateArray();
    for (int i = 0; i < r->step_count; i++) {
        cJSON *s = cJSON_CreateObject();
        cJSON_AddNumberToObject(s, "type", r->steps[i].type);
        cJSON_AddStringToObject(s, "name", r->steps[i].name);
        cJSON_AddNumberToObject(s, "temp", r->steps[i].temp);
        cJSON_AddNumberToObject(s, "duration_s", r->steps[i].duration_sec);
        cJSON_AddBoolToObject(s, "wait_temp", r->steps[i].wait_for_temp);
        cJSON_AddStringToObject(s, "notes", r->steps[i].notes);
        cJSON_AddItemToArray(steps, s);
    }
    cJSON_AddItemToObject(root, "steps", steps);

    char *json = cJSON_Print(root);
    FILE *f = fopen(path, "w");
    if (!f) {
        free(json);
        cJSON_Delete(root);
        return false;
    }
    fputs(json, f);
    fclose(f);

    free(json);
    cJSON_Delete(root);
    return true;
}

static void json_str(const cJSON *obj, const char *key, char *dst, size_t size) {
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(j) && j->valuestring) snprintf(dst, size, "%s", j->valuestring);
}

static double json_num(const cJSON *obj, const char *key, double fallback) {
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(j) ? j->valuedouble : fallback;
}

static bool json_bool(const cJSON *obj, const char *key) {
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsBool(j) && cJSON_IsTrue(j);
}

bool beer_recipe_import(const char *path, beer_recipe_t *out) {
    if (!path || !out) return false;
    char buf[8192];
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;

    cJSON *root = cJSON_Parse(buf);
    if (!root) return false;

    memset(out, 0, sizeof(*out));
    json_str(root, "name", out->name, sizeof(out->name));
    out->batch_size_l = (float)json_num(root, "batch_l", 0.0);
    out->og = (float)json_num(root, "og", 0.0);
    out->fg = (float)json_num(root, "fg", 0.0);
    out->ibu = (float)json_num(root, "ibu", 0.0);
    out->srm = (float)json_num(root, "srm", 0.0);

    const cJSON *steps = cJSON_GetObjectItemCaseSensitive(root, "steps");
    if (cJSON_IsArray(steps)) {
        int count = cJSON_GetArraySize(steps);
        for (int i = 0; i < count && i < BEER_MAX_STEPS; i++) {
            const cJSON *s = cJSON_GetArrayItem(steps, i);
            if (!cJSON_IsObject(s)) continue;
            beer_step_t *dst = &out->steps[out->step_count];
            dst->type = (uint8_t)json_num(s, "type", BST_CUSTOM);
            json_str(s, "name", dst->name, sizeof(dst->name));
            dst->temp = (float)json_num(s, "temp", 0.0);
            double dur = json_num(s, "duration_s", 0.0);
            dst->duration_sec = (dur > 0.0 && dur < UINT32_MAX) ? (uint32_t)dur : 0;
            dst->wait_for_temp = json_bool(s, "wait_temp");
            json_str(s, "notes", dst->notes, sizeof(dst->notes));
            out->step_count++;
        }
    }
    cJSON_Delete(root);
    return out->name[0] != '\0' || out->step_count > 0;
}

bool beer_recipe_save(const beer_recipe_t *r) {
    if (!r) return false;
    recipes_dir_ensure();

    char safe_name[64];
    snprintf(safe_name, sizeof(safe_name), "%s", r->name[0] ? r->name : "recipe");
    for (char *p = safe_name; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ' ') *p = '_';
    }
    if (safe_name[0] == '.' || safe_name[0] == '\0') {
        snprintf(safe_name, sizeof(safe_name), "recipe");
    }
    char path[256];
    snprintf(path, sizeof(path), "%s/beer_%s.json", BEER_RECIPE_DIR, safe_name);
    return beer_recipe_export(r, path);
}

bool beer_recipe_delete(int idx) {
    if (idx < 0 || idx >= s_count) return false;
    for (int i = idx; i < s_count - 1; i++) s_recipes[i] = s_recipes[i + 1];
    s_count--;
    if (s_pending_slot == idx) s_pending_slot = -1;
    else if (s_pending_slot > idx) s_pending_slot--;
    return true;
}

void beer_recipe_start(int idx) {
    if (idx < 0 || idx >= s_count) return;
    s_current_playing = idx;
    s_current_step = 0;
    events_log(EVENT_INFO, "Beer start: %s", s_recipes[idx].name);
}

void beer_recipe_next_step(void) {
    beer_recipe_t *r = beer_recipe_get(s_current_playing);
    if (!r) return;
    if (s_current_step < r->step_count - 1) {
        s_current_step++;
        events_log(EVENT_STAGE_CHANGE, "Beer step %d/%d: %s",
                   s_current_step + 1, r->step_count,
                   r->steps[s_current_step].name);
    }
}

void beer_recipe_prev_step(void) {
    if (s_current_step > 0) s_current_step--;
}

int beer_recipe_current_step(void) { return s_current_step; }