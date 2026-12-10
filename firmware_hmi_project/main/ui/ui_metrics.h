#pragma once

/*
 * Гибридное масштабирование для Waveshare ESP32-S3-Touch-LCD-7 (800x480).
 *
 * Базовый UI рассчитан на 800x480. Масштабирование применяется при необходимости,
 * потому что 320 * 1.5 = 480 (по высоте упираемся точно).
 *
 * Но безопасность и крупные значения лучше оставить крупными,
 * а вторичную информацию (лог, диагностику) можно уплотнить.
 */

#define UI_SCALE_SAFE   1.50f   // E-STOP, Start/Stop, KPI
#define UI_SCALE_MAIN   1.35f   // карточки, заголовки
#define UI_SCALE_DENSE  1.20f   // лог, таблицы, диагностика

#define UI_PX(x)        ((int)(((x) * UI_SCALE_SAFE)  + 0.5f))
#define UI_PX_MID(x)    ((int)(((x) * UI_SCALE_MAIN)  + 0.5f))
#define UI_PX_DENSE(x)  ((int)(((x) * UI_SCALE_DENSE) + 0.5f))

/* Базовые отступы */
#define UI_PAD_XS       UI_PX_DENSE(4)
#define UI_PAD_SM       UI_PX_DENSE(8)
#define UI_PAD_MD       UI_PX_MID(12)
#define UI_PAD_LG       UI_PX_MID(16)

/* Высоты зон */
#define UI_HEADER_H     UI_PX(56)      // 84 px
#define UI_CARDS_H      UI_PX_MID(104) // ~140 px
#define UI_POWER_H      UI_PX_DENSE(54)// ~65 px
#define UI_STATUS_W     UI_PX_DENSE(150)// 180 px
#define UI_EVENTS_H     UI_PX_DENSE(64) // 77 px

/* Элементы */
#define UI_BTN_H        UI_PX(40)      // 60 px — уверенное нажатие
#define UI_CARD_R       10
#define UI_ROW_R        10

/* Цвета (тёмная тема HMI) — сгенерированы из design/tokens.json */
#include "../design_tokens.h"

#define UI_BG           DT_COLOR_HMI_BG_DEEP
#define UI_CARD         DT_COLOR_HMI_SURFACE
#define UI_CARD_ALT     DT_COLOR_HMI_SURFACE_ALT
#define UI_TEXT         DT_COLOR_HMI_TEXT
#define UI_MUTED        DT_COLOR_HMI_TEXT_MUTED
#define UI_BLUE         DT_COLOR_HMI_ACCENT
#define UI_GREEN        DT_COLOR_HMI_SUCCESS
#define UI_RED          DT_COLOR_HMI_DANGER
#define UI_AMBER        DT_COLOR_HMI_WARNING

/* Futuristic industrial palette (точная тёмная тема HMI) */
#define UI_NEON_CYAN    DT_COLOR_HMI_ACCENT
#define UI_NEON_BLUE    DT_COLOR_HMI_ACCENT
#define UI_BRIGHT_GREEN DT_COLOR_HMI_SUCCESS
#define UI_WARN_YELLOW  DT_COLOR_HMI_WARNING
#define UI_WARN_ORANGE  DT_COLOR_HMI_WARNING
#define UI_WHITE        DT_COLOR_HMI_TEXT
#define UI_MUTED_BLUE   DT_COLOR_HMI_TEXT_MUTED
#define UI_GLASS        DT_COLOR_HMI_SURFACE
#define UI_GLASS_ALT    DT_COLOR_HMI_SURFACE_ALT

/* Верхний оттенок фонового градиента экрана (HTML-макет). */
#define UI_HMI_BG_TOP            0x0A1D38

/* Дополнительные роли из design/tokens.json (HMI LVGL) */
#define UI_ON_ACCENT_CONTAINER   DT_COLOR_ON_ACCENT_CONTAINER
#define UI_DANGER_SOFT           DT_COLOR_DANGER_SOFT_SOLID
#define UI_HMI_BG_DEEP           DT_COLOR_HMI_BG_DEEP
#define UI_HMI_BORDER            DT_COLOR_HMI_BORDER_MUTED
#define UI_HMI_CARD_BORDER       DT_COLOR_HMI_SURFACE_BORDER
#define UI_HMI_TILE_BG           DT_COLOR_HMI_TILE_BG
#define UI_HMI_TILE_BORDER       DT_COLOR_HMI_TILE_BORDER
#define UI_HMI_LINE              DT_COLOR_HMI_NEON_CYAN
#define UI_HMI_PANEL_BG          DT_COLOR_HMI_PANEL_BG
#define UI_HMI_PANEL_BORDER      DT_COLOR_HMI_PANEL_BORDER
#define UI_HMI_TEXT_SECONDARY    DT_COLOR_HMI_TEXT_SECONDARY_BRIGHT
#define UI_HMI_SUCCESS_DARK      DT_COLOR_HMI_SUCCESS_DARK
#define UI_HMI_DANGER_BRIGHT     DT_COLOR_HMI_DANGER_BRIGHT
#define UI_HMI_CHART_TEMP        DT_COLOR_HMI_CHART_TEMP
#define UI_HMI_CHART_STEAM       DT_COLOR_HMI_CHART_STEAM
