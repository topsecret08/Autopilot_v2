#pragma once

#include "lvgl.h"

/*
 * Свайпы HMI в стиле Android:
 *   справа налево  (finger left)   — вперёд по истории;
 *   слева направо  (finger right)  — назад;
 *   сверху вниз от верхней кромки  — «шторка» с иконками быстрого доступа;
 *   снизу вверх от нижней кромки   — панель быстрых переходов.
 *
 * Жесты обрабатываются штатным LVGL (LV_EVENT_GESTURE), флаги
 * EVENT_BUBBLE / GESTURE_BUBBLE расставляются по дереву активного экрана,
 * чтобы жест с любого дочернего объекта доходил до экрана.
 */

/* Создаёт таймер, который цепляет обработчики к каждому новому экрану. */
void ui_gestures_init(void);
void ui_gestures_configure(bool horizontal, bool shade, bool quick);

/* Явно подключить экран (вызывается навигацией; таймер — страховка). */
void ui_gestures_attach(lv_obj_t *scr);

/* Разрешить всплытие событий/жестов от root и всех потомков. */
void ui_gestures_enable_bubbling(lv_obj_t *root);

/* Закрыть шторку и панель быстрых переходов, если открыты. */
void ui_gestures_close(void);
