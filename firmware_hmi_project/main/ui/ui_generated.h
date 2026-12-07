#pragma once

#include <stdint.h>
#include "lvgl.h"

/* ---------------------------------------------------------------
 * СГЕНЕРИРОВАНО tools/gen_ui.py из ui_tree/menu_tree.json.
 * НЕ РЕДАКТИРУЙТЕ ВРУЧНУЮ — изменения будут перезаписаны.
 * Экранов: 130. Разрешение: 800x480. LVGL 8.3.
 * --------------------------------------------------------------- */

typedef enum {
    UI_GEN_HELP,
    UI_GEN_HELP_CURRENT,
    UI_GEN_HELP_GLOSSARY,
    UI_GEN_HELP_SAFETY,
    UI_GEN_HELP_ABOUT,
    UI_GEN_CALCULATORS,
    UI_GEN_CALC_STRENGTH,
    UI_GEN_CALC_TEMP,
    UI_GEN_CALC_FLOW,
    UI_GEN_CALC_UNITS,
    UI_GEN_MAIN,
    UI_GEN_MODES,
    UI_GEN_SETTINGS,
    UI_GEN_PARAMS,
    UI_GEN_EQUIPMENT,
    UI_GEN_LIMITS,
    UI_GEN_RECIPE_LOAD,
    UI_GEN_RECIPE_SAVE,
    UI_GEN_RECIPE_IO,
    UI_GEN_ALARMS,
    UI_GEN_JOURNAL,
    UI_GEN_REPORT,
    UI_GEN_MODE_DISTILLATION,
    UI_GEN_DASH_DISTILLATION,
    UI_GEN_CHARTS_DISTILLATION,
    UI_GEN_MODE_RECTIFICATION,
    UI_GEN_DASH_RECTIFICATION,
    UI_GEN_CHARTS_RECTIFICATION,
    UI_GEN_MODE_BEER,
    UI_GEN_DASH_BEER,
    UI_GEN_CHARTS_BEER,
    UI_GEN_MODE_PVK,
    UI_GEN_DASH_PVK,
    UI_GEN_CHARTS_PVK,
    UI_GEN_MODE_NBK,
    UI_GEN_DASH_NBK,
    UI_GEN_CHARTS_NBK,
    UI_GEN_MODE_VACUUM,
    UI_GEN_DASH_VACUUM,
    UI_GEN_CHARTS_VACUUM,
    UI_GEN_MODE_DOUBLE,
    UI_GEN_DASH_DOUBLE,
    UI_GEN_CHARTS_DOUBLE,
    UI_GEN_MODE_FERMENTATION,
    UI_GEN_DASH_FERMENTATION,
    UI_GEN_CHARTS_FERMENTATION,
    UI_GEN_PREPARATION,
    UI_GEN_PREP_IMPORT,
    UI_GEN_PREP_IMPORT_FILE,
    UI_GEN_PREP_IMPORT_CAN,
    UI_GEN_PREP_IMPORT_VERIFY,
    UI_GEN_PREP_EQUIPMENT,
    UI_GEN_PREP_EQ_SCAN,
    UI_GEN_PREP_EQ_MAP,
    UI_GEN_PREP_EQ_VERSIONS,
    UI_GEN_PREP_PROFILES,
    UI_GEN_PREP_PROF_LIST,
    UI_GEN_PREP_PROF_NEW,
    UI_GEN_PREP_PROF_COPY,
    UI_GEN_PREP_PROF_DELETE,
    UI_GEN_PREP_CALIBRATION,
    UI_GEN_PREP_CAL_TEMP,
    UI_GEN_PREP_CAL_LEVEL,
    UI_GEN_PREP_CAL_ACTUATORS,
    UI_GEN_PREP_CHECK,
    UI_GEN_PREP_CHECK_LIST,
    UI_GEN_PREP_CHECK_VALVES,
    UI_GEN_PREP_CHECK_SEAL,
    UI_GEN_PREP_CHECK_HEAT,
    UI_GEN_PREP_EXPORT,
    UI_GEN_DIAGNOSTICS,
    UI_GEN_DIAG_EQUIPMENT,
    UI_GEN_DIAG_TEST,
    UI_GEN_DIAG_TEST_SENSORS,
    UI_GEN_DIAG_TEST_ACTUATORS,
    UI_GEN_DIAG_TEST_RESULT,
    UI_GEN_DIAG_JOURNAL,
    UI_GEN_DIAG_JOURNAL_EVENTS,
    UI_GEN_DIAG_JOURNAL_ALARMS,
    UI_GEN_DIAG_JOURNAL_CAN,
    UI_GEN_DIAG_ACTUATORS,
    UI_GEN_DIAG_ACT_STATE,
    UI_GEN_DIAG_ACT_MANUAL,
    UI_GEN_DIAG_ACT_LOCKS,
    UI_GEN_DIAG_AI,
    UI_GEN_DIAG_AI_STATUS,
    UI_GEN_DIAG_AI_PREDICT,
    UI_GEN_DIAG_AI_LOG,
    UI_GEN_DIAG_AI_UPDATE,
    UI_GEN_DIAG_NETWORK,
    UI_GEN_DIAG_NET_CAN,
    UI_GEN_DIAG_NET_WIFI,
    UI_GEN_DIAG_NET_API,
    UI_GEN_DIAG_NET_PING,
    UI_GEN_DIAG_EXPORT,
    UI_GEN_SYSTEM,
    UI_GEN_SYS_INTERFACE,
    UI_GEN_SYS_UI_THEME,
    UI_GEN_SYS_UI_BRIGHTNESS,
    UI_GEN_SYS_UI_FONT,
    UI_GEN_SYS_UI_INPUT,
    UI_GEN_SYS_ROLES,
    UI_GEN_SYS_ROLES_LIST,
    UI_GEN_SYS_ROLES_RIGHTS,
    UI_GEN_SYS_ROLES_PIN,
    UI_GEN_SYS_ROLES_PERMANENT,
    UI_GEN_SYS_IO,
    UI_GEN_SYS_IO_BACKUP,
    UI_GEN_SYS_IO_RESTORE,
    UI_GEN_SYS_IO_FACTORY,
    UI_GEN_SYS_UPDATE,
    UI_GEN_SYS_UPDATE_CHECK,
    UI_GEN_SYS_UPDATE_HMI,
    UI_GEN_SYS_UPDATE_CTRL,
    UI_GEN_SYS_UPDATE_ROLLBACK,
    UI_GEN_SYS_API,
    UI_GEN_SYS_API_ENDPOINTS,
    UI_GEN_SYS_API_TOKEN,
    UI_GEN_SYS_API_RATE,
    UI_GEN_SYS_API_CLIENTS,
    UI_GEN_SYS_LANGUAGE,
    UI_GEN_SYS_LANG_RU,
    UI_GEN_SYS_LANG_EN,
    UI_GEN_SYS_LANG_DATE,
    UI_GEN_SYS_LANG_UNITS,
    UI_GEN_SYS_SERVICE,
    UI_GEN_SYS_SRV_STATUS,
    UI_GEN_SYS_SRV_TEMP,
    UI_GEN_SYS_SRV_LOGS,
    UI_GEN_SYS_SRV_REBOOT,
    UI_GEN_COUNT = 130
} ui_gen_screen_t;

/* Создать экран и сделать его активным. */
lv_obj_t *ui_gen_screen_create(ui_gen_screen_t id, lv_event_cb_t on_select);
const char *ui_gen_title(ui_gen_screen_t id);
const char *ui_gen_id_name(ui_gen_screen_t id);
ui_gen_screen_t ui_gen_parent(ui_gen_screen_t id);
int ui_gen_child_count(ui_gen_screen_t id);
ui_gen_screen_t ui_gen_child(ui_gen_screen_t id, int n);
int ui_gen_find(const char *id_name);

/* Вызывать 1 раз/сек из main loop для часов в шапке. */
void ui_gen_clock_tick(void);

/* Если время приходит из телеметрии контроллера. */
void ui_gen_clock_set_epoch(uint32_t epoch);

/* Включить глобальные иконки ? и fx в шапке. */
void ui_gen_init_overlays(void);
