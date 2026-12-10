#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Своя схема экрана режима: блоки рисуются по JSON-файлу с TF-карты.
 * Файл готовит конфигуратор на компьютере, прошивка не пересобирается.
 *
 * Путь: /sdcard/schemes/<имя>.json
 *
 * {
 *   "format": "automatika.mode_screen/1",
 *   "title": "Моя схема",
 *   "background": "#030812",
 *   "blocks": [
 *     {"type": "panel", "x": 40, "y": 60, "w": 260, "h": 240,
 *      "color": "#13284C", "border": "#2F6A93", "radius": 12},
 *     {"type": "text", "x": 60, "y": 76, "w": 220, "h": 24,
 *      "text": "Куб", "font": 18, "color": "#A9DCFF"},
 *     {"type": "value", "x": 60, "y": 110, "w": 220, "h": 44,
 *      "font": 28, "color": "#22D3EE", "decimals": 1, "suffix": " °C",
 *      "bind": {"source": "mode_field", "mode": 1, "field": 2}},
 *     {"type": "image", "x": 310, "y": 250, "rotate": 90,
 *      "file": "images/cube.png"},
 *     {"type": "button", "x": 600, "y": 396, "w": 160, "h": 56,
 *      "text": "STOP", "font": 18, "color": "#3A2023",
 *      "border": "#6B3035", "radius": 10,
 *      "action": {"type": "cmd", "cmd": "stop"}}
 *   ]
 * }
 *
 * Поля блока:
 *   type    panel | text | value | button | image
 *   x,y,w,h пиксели на панели 800x480; w/h = 0 — по размеру текста
 *   color   заливка "#RRGGBB"; border — рамка; radius — скругление, px
 *   font    12, 14, 16, 18, 20, 24, 28, 32; text_color — цвет текста
 *   align   left | center | right
 *   decimals, suffix — для type=value
 *   bind    {"source":"mode_field","mode":M,"field":F} |
 *           {"source":"param","index":I}
 *   action  {"type":"cmd","cmd":"start","mode":M,"value":V}   — команда
 *           {"type":"param_edit","mode":M,"field":F,
 *            "min":0,"max":100,"decimals":1,"suffix":" °C"}   — уставка
 *           {"type":"actuator","channel":C,"ms":3000,
 *            "confirm":true}                                — проверка канала
 *
 * Картинка (type=image):
 *   file    PNG на TF-карте: "images/cube.png" или "/sdcard/images/cube.png"
 *   x,y     левый верхний угол; размер — как у файла
 *   rotate  угол поворота в градусах: 0, 90, 180, 270 (годится любой 0..359)
 *   w,h     ширина и высота рамки, если картинки нет на карте (по умолчанию
 *           160x80). На саму картинку не влияют.
 *
 * LVGL берёт PNG прямо с карты и держит раскодированные картинки в своём
 * кеше, поэтому файл не занимает память контроллера постоянно.
 * Поворот работает только у картинок. У блоков panel/text/value/button поля
 * rotate нет: LVGL 8 не поворачивает эти виджеты.
 */

/* Собрать схему из строки. parent — куда рисовать (экран или контейнер). */
lv_obj_t *ui_scheme_build(lv_obj_t *parent, const char *json, size_t len);

/* Собрать схему из файла на TF-карте. */
lv_obj_t *ui_scheme_build_file(lv_obj_t *parent, const char *path);

/* Удалить построенную схему и остановить обновление значений. */
void ui_scheme_clear(void);

/* Сколько блоков в текущей схеме (0 — схема не загружена). */
int ui_scheme_block_count(void);

#ifdef __cplusplus
}
#endif
