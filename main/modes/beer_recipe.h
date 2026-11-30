#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "beer_presets.h"

#define BEER_MAX_STEPS  32
#define BEER_MAX_RECIPES 20

// Рецепты пользователя хранятся в локальном SPIFFS контроллера;
// рецепт, полученный с HMI по CAN, временно лежит в BEER_PENDING_PATH.
#define BEER_RECIPE_DIR   "/spiffs/recipes"
#define BEER_PENDING_PATH "/spiffs/pending_recipe.json"

typedef struct {
    char        name[48];
    uint8_t     step_count;
    beer_step_t steps[BEER_MAX_STEPS];
    float       batch_size_l;
    float       og, fg;
    float       ibu, srm;
    uint32_t    created_ms;
} beer_recipe_t;

void  beer_recipe_init(void);
int   beer_recipe_list(beer_recipe_t **out);
beer_recipe_t* beer_recipe_new(void);
beer_recipe_t* beer_recipe_get(int idx);
bool  beer_recipe_save(const beer_recipe_t *r);
bool  beer_recipe_delete(int idx);
bool  beer_recipe_export(const beer_recipe_t *r, const char *path);
bool  beer_recipe_import(const char *path, beer_recipe_t *out);

// Подхватить рецепт, загруженный с HMI в BEER_PENDING_PATH, в список.
// Возвращает true и индекс слота в out_idx (необязателен) при успехе.
bool  beer_recipe_load_pending(int *out_idx);

// Runtime
void  beer_recipe_start(int idx);
void  beer_recipe_next_step(void);
void  beer_recipe_prev_step(void);
int   beer_recipe_current_step(void);