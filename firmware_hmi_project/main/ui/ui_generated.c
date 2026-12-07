/* СГЕНЕРИРОВАНО tools/gen_ui.py — НЕ РЕДАКТИРОВАТЬ ВРУЧНУЮ. */

#include "ui_generated.h"
#include "ui_futuristic.h"
#include "ui_metrics.h"
#include "ui_fonts.h"
#include <string.h>
#include "ui_docs.h"
#include "ui_gen_content.h"
#include "ui_nav.h"

#include <stdint.h>
#include "ai/page_predictor.h"

static const char * const s_titles[] = {
    "СПРАВКА", /* help */
    "Справка по экрану", /* help_current */
    "Глоссарий", /* help_glossary */
    "Безопасность / E-STOP", /* help_safety */
    "О версии HMI", /* help_about */
    "КАЛЬКУЛЯТОРЫ", /* calculators */
    "Крепость / объём / спирт", /* calc_strength */
    "Температура / давление", /* calc_temp */
    "Расход / время отбора", /* calc_flow */
    "Конвертация единиц", /* calc_units */
    "ГЛАВНОЕ МЕНЮ", /* main */
    "РЕЖИМЫ", /* modes */
    "Настройка режима", /* settings */
    "Параметры процесса", /* params */
    "Оборудование и каналы", /* equipment */
    "Пределы и безопасность", /* limits */
    "Загрузить рецепт", /* recipe_load */
    "Сохранить рецепт", /* recipe_save */
    "Импорт / Экспорт", /* recipe_io */
    "Аварии / E-STOP", /* alarms */
    "Журнал", /* journal */
    "Отчёт / Экспорт", /* report */
    "ДИСТИЛЯЦИЯ", /* mode_distillation */
    "Дашборд", /* dash_distillation */
    "Графики", /* charts_distillation */
    "РЕКТИФИКАЦИЯ", /* mode_rectification */
    "Дашборд", /* dash_rectification */
    "Графики", /* charts_rectification */
    "ПИВОВАРНЯ", /* mode_beer */
    "Дашборд", /* dash_beer */
    "Графики", /* charts_beer */
    "ПВК", /* mode_pvk */
    "Дашборд", /* dash_pvk */
    "Графики", /* charts_pvk */
    "НБК", /* mode_nbk */
    "Дашборд", /* dash_nbk */
    "Графики", /* charts_nbk */
    "ВАКУУМ", /* mode_vacuum */
    "Дашборд", /* dash_vacuum */
    "Графики", /* charts_vacuum */
    "ДВОЙНАЯ ПЕРЕГОНКА", /* mode_double */
    "Дашборд", /* dash_double */
    "Графики", /* charts_double */
    "БРОЖЕНИЕ", /* mode_fermentation */
    "Дашборд", /* dash_fermentation */
    "Графики", /* charts_fermentation */
    "ПОДГОТОВКА", /* preparation */
    "Импорт настроек режима", /* prep_import */
    "Из файла", /* prep_import_file */
    "С контроллера по CAN", /* prep_import_can */
    "Проверка и применение", /* prep_import_verify */
    "Доступное оборудование", /* prep_equipment */
    "Сканирование", /* prep_eq_scan */
    "Карта каналов", /* prep_eq_map */
    "Версии / прошивки", /* prep_eq_versions */
    "Профили", /* prep_profiles */
    "Список", /* prep_prof_list */
    "Создать", /* prep_prof_new */
    "Копировать", /* prep_prof_copy */
    "Удалить / Экспорт", /* prep_prof_delete */
    "Калибровка", /* prep_calibration */
    "Датчики температуры", /* prep_cal_temp */
    "Уровень / поток / давление", /* prep_cal_level */
    "Исполнители и нулевые точки", /* prep_cal_actuators */
    "Предпусковая проверка", /* prep_check */
    "Чек-лист", /* prep_check_list */
    "Тест клапанов", /* prep_check_valves */
    "Герметичность", /* prep_check_seal */
    "Нагрев / промывка", /* prep_check_heat */
    "Экспорт настроек", /* prep_export */
    "ДИАГНОСТИКА", /* diagnostics */
    "Доступное оборудование", /* diag_equipment */
    "Тест датчиков и исполнителей", /* diag_test */
    "Датчики", /* diag_test_sensors */
    "Клапаны / насосы / ТЭН", /* diag_test_actuators */
    "Результат теста", /* diag_test_result */
    "Журнал", /* diag_journal */
    "События", /* diag_journal_events */
    "Аварии", /* diag_journal_alarms */
    "Ошибки CAN / CRC", /* diag_journal_can */
    "Приводы", /* diag_actuators */
    "Состояния", /* diag_act_state */
    "Ручное управление", /* diag_act_manual */
    "Блокировки", /* diag_act_locks */
    "AI МОДУЛИ", /* diag_ai */
    "Статус моделей", /* diag_ai_status */
    "Прогнозы / рекомендации", /* diag_ai_predict */
    "Журнал прогнозов", /* diag_ai_log */
    "Обновление моделей", /* diag_ai_update */
    "Сеть", /* diag_network */
    "CAN", /* diag_net_can */
    "Wi-Fi / Ethernet", /* diag_net_wifi */
    "API-клиенты", /* diag_net_api */
    "Ping / задержка", /* diag_net_ping */
    "Экспорт отчёта", /* diag_export */
    "СИСТЕМА", /* system */
    "Интерфейс", /* sys_interface */
    "Тема", /* sys_ui_theme */
    "Яркость", /* sys_ui_brightness */
    "Размер шрифтов", /* sys_ui_font */
    "Кнопки / энкодер", /* sys_ui_input */
    "Роли", /* sys_roles */
    "Список ролей", /* sys_roles_list */
    "Права доступа", /* sys_roles_rights */
    "PIN / вход", /* sys_roles_pin */
    "Включить навсегда", /* sys_roles_permanent */
    "Импорт и экспорт настроек", /* sys_io */
    "Backup", /* sys_io_backup */
    "Restore", /* sys_io_restore */
    "Factory reset", /* sys_io_factory */
    "Обновление", /* sys_update */
    "Проверить версии", /* sys_update_check */
    "Обновить HMI", /* sys_update_hmi */
    "Обновить контроллер", /* sys_update_ctrl */
    "Откат / Rollback", /* sys_update_rollback */
    "API", /* sys_api */
    "Endpoints", /* sys_api_endpoints */
    "Токен", /* sys_api_token */
    "Rate limit", /* sys_api_rate */
    "Активные клиенты", /* sys_api_clients */
    "Язык", /* sys_language */
    "Русский", /* sys_lang_ru */
    "English", /* sys_lang_en */
    "Формат даты", /* sys_lang_date */
    "Единицы измерения", /* sys_lang_units */
    "Сервис", /* sys_service */
    "Uptime / Heap / PSRAM", /* sys_srv_status */
    "Температура CPU", /* sys_srv_temp */
    "Логи HMI", /* sys_srv_logs */
    "Перезагрузка", /* sys_srv_reboot */
};

static const char * const s_ids[] = {
    "help",
    "help_current",
    "help_glossary",
    "help_safety",
    "help_about",
    "calculators",
    "calc_strength",
    "calc_temp",
    "calc_flow",
    "calc_units",
    "main",
    "modes",
    "settings",
    "params",
    "equipment",
    "limits",
    "recipe_load",
    "recipe_save",
    "recipe_io",
    "alarms",
    "journal",
    "report",
    "mode_distillation",
    "dash_distillation",
    "charts_distillation",
    "mode_rectification",
    "dash_rectification",
    "charts_rectification",
    "mode_beer",
    "dash_beer",
    "charts_beer",
    "mode_pvk",
    "dash_pvk",
    "charts_pvk",
    "mode_nbk",
    "dash_nbk",
    "charts_nbk",
    "mode_vacuum",
    "dash_vacuum",
    "charts_vacuum",
    "mode_double",
    "dash_double",
    "charts_double",
    "mode_fermentation",
    "dash_fermentation",
    "charts_fermentation",
    "preparation",
    "prep_import",
    "prep_import_file",
    "prep_import_can",
    "prep_import_verify",
    "prep_equipment",
    "prep_eq_scan",
    "prep_eq_map",
    "prep_eq_versions",
    "prep_profiles",
    "prep_prof_list",
    "prep_prof_new",
    "prep_prof_copy",
    "prep_prof_delete",
    "prep_calibration",
    "prep_cal_temp",
    "prep_cal_level",
    "prep_cal_actuators",
    "prep_check",
    "prep_check_list",
    "prep_check_valves",
    "prep_check_seal",
    "prep_check_heat",
    "prep_export",
    "diagnostics",
    "diag_equipment",
    "diag_test",
    "diag_test_sensors",
    "diag_test_actuators",
    "diag_test_result",
    "diag_journal",
    "diag_journal_events",
    "diag_journal_alarms",
    "diag_journal_can",
    "diag_actuators",
    "diag_act_state",
    "diag_act_manual",
    "diag_act_locks",
    "diag_ai",
    "diag_ai_status",
    "diag_ai_predict",
    "diag_ai_log",
    "diag_ai_update",
    "diag_network",
    "diag_net_can",
    "diag_net_wifi",
    "diag_net_api",
    "diag_net_ping",
    "diag_export",
    "system",
    "sys_interface",
    "sys_ui_theme",
    "sys_ui_brightness",
    "sys_ui_font",
    "sys_ui_input",
    "sys_roles",
    "sys_roles_list",
    "sys_roles_rights",
    "sys_roles_pin",
    "sys_roles_permanent",
    "sys_io",
    "sys_io_backup",
    "sys_io_restore",
    "sys_io_factory",
    "sys_update",
    "sys_update_check",
    "sys_update_hmi",
    "sys_update_ctrl",
    "sys_update_rollback",
    "sys_api",
    "sys_api_endpoints",
    "sys_api_token",
    "sys_api_rate",
    "sys_api_clients",
    "sys_language",
    "sys_lang_ru",
    "sys_lang_en",
    "sys_lang_date",
    "sys_lang_units",
    "sys_service",
    "sys_srv_status",
    "sys_srv_temp",
    "sys_srv_logs",
    "sys_srv_reboot",
};

static const int16_t s_parent[] = {
    10, /* help */
    0, /* help_current */
    0, /* help_glossary */
    0, /* help_safety */
    0, /* help_about */
    10, /* calculators */
    5, /* calc_strength */
    5, /* calc_temp */
    5, /* calc_flow */
    5, /* calc_units */
    -1, /* main */
    10, /* modes */
    11, /* settings */
    12, /* params */
    12, /* equipment */
    12, /* limits */
    12, /* recipe_load */
    12, /* recipe_save */
    12, /* recipe_io */
    11, /* alarms */
    11, /* journal */
    11, /* report */
    11, /* mode_distillation */
    22, /* dash_distillation */
    22, /* charts_distillation */
    11, /* mode_rectification */
    25, /* dash_rectification */
    25, /* charts_rectification */
    11, /* mode_beer */
    28, /* dash_beer */
    28, /* charts_beer */
    11, /* mode_pvk */
    31, /* dash_pvk */
    31, /* charts_pvk */
    11, /* mode_nbk */
    34, /* dash_nbk */
    34, /* charts_nbk */
    11, /* mode_vacuum */
    37, /* dash_vacuum */
    37, /* charts_vacuum */
    11, /* mode_double */
    40, /* dash_double */
    40, /* charts_double */
    11, /* mode_fermentation */
    43, /* dash_fermentation */
    43, /* charts_fermentation */
    10, /* preparation */
    46, /* prep_import */
    47, /* prep_import_file */
    47, /* prep_import_can */
    47, /* prep_import_verify */
    46, /* prep_equipment */
    51, /* prep_eq_scan */
    51, /* prep_eq_map */
    51, /* prep_eq_versions */
    46, /* prep_profiles */
    55, /* prep_prof_list */
    55, /* prep_prof_new */
    55, /* prep_prof_copy */
    55, /* prep_prof_delete */
    46, /* prep_calibration */
    60, /* prep_cal_temp */
    60, /* prep_cal_level */
    60, /* prep_cal_actuators */
    46, /* prep_check */
    64, /* prep_check_list */
    64, /* prep_check_valves */
    64, /* prep_check_seal */
    64, /* prep_check_heat */
    46, /* prep_export */
    10, /* diagnostics */
    70, /* diag_equipment */
    70, /* diag_test */
    72, /* diag_test_sensors */
    72, /* diag_test_actuators */
    72, /* diag_test_result */
    70, /* diag_journal */
    76, /* diag_journal_events */
    76, /* diag_journal_alarms */
    76, /* diag_journal_can */
    70, /* diag_actuators */
    80, /* diag_act_state */
    80, /* diag_act_manual */
    80, /* diag_act_locks */
    70, /* diag_ai */
    84, /* diag_ai_status */
    84, /* diag_ai_predict */
    84, /* diag_ai_log */
    84, /* diag_ai_update */
    70, /* diag_network */
    89, /* diag_net_can */
    89, /* diag_net_wifi */
    89, /* diag_net_api */
    89, /* diag_net_ping */
    70, /* diag_export */
    10, /* system */
    95, /* sys_interface */
    96, /* sys_ui_theme */
    96, /* sys_ui_brightness */
    96, /* sys_ui_font */
    96, /* sys_ui_input */
    95, /* sys_roles */
    101, /* sys_roles_list */
    101, /* sys_roles_rights */
    101, /* sys_roles_pin */
    101, /* sys_roles_permanent */
    95, /* sys_io */
    106, /* sys_io_backup */
    106, /* sys_io_restore */
    106, /* sys_io_factory */
    95, /* sys_update */
    110, /* sys_update_check */
    110, /* sys_update_hmi */
    110, /* sys_update_ctrl */
    110, /* sys_update_rollback */
    95, /* sys_api */
    115, /* sys_api_endpoints */
    115, /* sys_api_token */
    115, /* sys_api_rate */
    115, /* sys_api_clients */
    95, /* sys_language */
    120, /* sys_lang_ru */
    120, /* sys_lang_en */
    120, /* sys_lang_date */
    120, /* sys_lang_units */
    95, /* sys_service */
    125, /* sys_srv_status */
    125, /* sys_srv_temp */
    125, /* sys_srv_logs */
    125, /* sys_srv_reboot */
};

static const uint16_t s_child_start[] = {
    0, /* help */
    4, /* help_current */
    4, /* help_glossary */
    4, /* help_safety */
    4, /* help_about */
    4, /* calculators */
    8, /* calc_strength */
    8, /* calc_temp */
    8, /* calc_flow */
    8, /* calc_units */
    8, /* main */
    12, /* modes */
    24, /* settings */
    30, /* params */
    30, /* equipment */
    30, /* limits */
    30, /* recipe_load */
    30, /* recipe_save */
    30, /* recipe_io */
    30, /* alarms */
    30, /* journal */
    30, /* report */
    30, /* mode_distillation */
    32, /* dash_distillation */
    32, /* charts_distillation */
    32, /* mode_rectification */
    34, /* dash_rectification */
    34, /* charts_rectification */
    34, /* mode_beer */
    36, /* dash_beer */
    36, /* charts_beer */
    36, /* mode_pvk */
    38, /* dash_pvk */
    38, /* charts_pvk */
    38, /* mode_nbk */
    40, /* dash_nbk */
    40, /* charts_nbk */
    40, /* mode_vacuum */
    42, /* dash_vacuum */
    42, /* charts_vacuum */
    42, /* mode_double */
    44, /* dash_double */
    44, /* charts_double */
    44, /* mode_fermentation */
    46, /* dash_fermentation */
    46, /* charts_fermentation */
    46, /* preparation */
    52, /* prep_import */
    55, /* prep_import_file */
    55, /* prep_import_can */
    55, /* prep_import_verify */
    55, /* prep_equipment */
    58, /* prep_eq_scan */
    58, /* prep_eq_map */
    58, /* prep_eq_versions */
    58, /* prep_profiles */
    62, /* prep_prof_list */
    62, /* prep_prof_new */
    62, /* prep_prof_copy */
    62, /* prep_prof_delete */
    62, /* prep_calibration */
    65, /* prep_cal_temp */
    65, /* prep_cal_level */
    65, /* prep_cal_actuators */
    65, /* prep_check */
    69, /* prep_check_list */
    69, /* prep_check_valves */
    69, /* prep_check_seal */
    69, /* prep_check_heat */
    69, /* prep_export */
    69, /* diagnostics */
    76, /* diag_equipment */
    76, /* diag_test */
    79, /* diag_test_sensors */
    79, /* diag_test_actuators */
    79, /* diag_test_result */
    79, /* diag_journal */
    82, /* diag_journal_events */
    82, /* diag_journal_alarms */
    82, /* diag_journal_can */
    82, /* diag_actuators */
    85, /* diag_act_state */
    85, /* diag_act_manual */
    85, /* diag_act_locks */
    85, /* diag_ai */
    89, /* diag_ai_status */
    89, /* diag_ai_predict */
    89, /* diag_ai_log */
    89, /* diag_ai_update */
    89, /* diag_network */
    93, /* diag_net_can */
    93, /* diag_net_wifi */
    93, /* diag_net_api */
    93, /* diag_net_ping */
    93, /* diag_export */
    93, /* system */
    100, /* sys_interface */
    104, /* sys_ui_theme */
    104, /* sys_ui_brightness */
    104, /* sys_ui_font */
    104, /* sys_ui_input */
    104, /* sys_roles */
    108, /* sys_roles_list */
    108, /* sys_roles_rights */
    108, /* sys_roles_pin */
    108, /* sys_roles_permanent */
    108, /* sys_io */
    111, /* sys_io_backup */
    111, /* sys_io_restore */
    111, /* sys_io_factory */
    111, /* sys_update */
    115, /* sys_update_check */
    115, /* sys_update_hmi */
    115, /* sys_update_ctrl */
    115, /* sys_update_rollback */
    115, /* sys_api */
    119, /* sys_api_endpoints */
    119, /* sys_api_token */
    119, /* sys_api_rate */
    119, /* sys_api_clients */
    119, /* sys_language */
    123, /* sys_lang_ru */
    123, /* sys_lang_en */
    123, /* sys_lang_date */
    123, /* sys_lang_units */
    123, /* sys_service */
    127, /* sys_srv_status */
    127, /* sys_srv_temp */
    127, /* sys_srv_logs */
    127, /* sys_srv_reboot */
};

static const uint8_t s_child_count[] = {
    4, /* help */
    0, /* help_current */
    0, /* help_glossary */
    0, /* help_safety */
    0, /* help_about */
    4, /* calculators */
    0, /* calc_strength */
    0, /* calc_temp */
    0, /* calc_flow */
    0, /* calc_units */
    4, /* main */
    12, /* modes */
    6, /* settings */
    0, /* params */
    0, /* equipment */
    0, /* limits */
    0, /* recipe_load */
    0, /* recipe_save */
    0, /* recipe_io */
    0, /* alarms */
    0, /* journal */
    0, /* report */
    2, /* mode_distillation */
    0, /* dash_distillation */
    0, /* charts_distillation */
    2, /* mode_rectification */
    0, /* dash_rectification */
    0, /* charts_rectification */
    2, /* mode_beer */
    0, /* dash_beer */
    0, /* charts_beer */
    2, /* mode_pvk */
    0, /* dash_pvk */
    0, /* charts_pvk */
    2, /* mode_nbk */
    0, /* dash_nbk */
    0, /* charts_nbk */
    2, /* mode_vacuum */
    0, /* dash_vacuum */
    0, /* charts_vacuum */
    2, /* mode_double */
    0, /* dash_double */
    0, /* charts_double */
    2, /* mode_fermentation */
    0, /* dash_fermentation */
    0, /* charts_fermentation */
    6, /* preparation */
    3, /* prep_import */
    0, /* prep_import_file */
    0, /* prep_import_can */
    0, /* prep_import_verify */
    3, /* prep_equipment */
    0, /* prep_eq_scan */
    0, /* prep_eq_map */
    0, /* prep_eq_versions */
    4, /* prep_profiles */
    0, /* prep_prof_list */
    0, /* prep_prof_new */
    0, /* prep_prof_copy */
    0, /* prep_prof_delete */
    3, /* prep_calibration */
    0, /* prep_cal_temp */
    0, /* prep_cal_level */
    0, /* prep_cal_actuators */
    4, /* prep_check */
    0, /* prep_check_list */
    0, /* prep_check_valves */
    0, /* prep_check_seal */
    0, /* prep_check_heat */
    0, /* prep_export */
    7, /* diagnostics */
    0, /* diag_equipment */
    3, /* diag_test */
    0, /* diag_test_sensors */
    0, /* diag_test_actuators */
    0, /* diag_test_result */
    3, /* diag_journal */
    0, /* diag_journal_events */
    0, /* diag_journal_alarms */
    0, /* diag_journal_can */
    3, /* diag_actuators */
    0, /* diag_act_state */
    0, /* diag_act_manual */
    0, /* diag_act_locks */
    4, /* diag_ai */
    0, /* diag_ai_status */
    0, /* diag_ai_predict */
    0, /* diag_ai_log */
    0, /* diag_ai_update */
    4, /* diag_network */
    0, /* diag_net_can */
    0, /* diag_net_wifi */
    0, /* diag_net_api */
    0, /* diag_net_ping */
    0, /* diag_export */
    7, /* system */
    4, /* sys_interface */
    0, /* sys_ui_theme */
    0, /* sys_ui_brightness */
    0, /* sys_ui_font */
    0, /* sys_ui_input */
    4, /* sys_roles */
    0, /* sys_roles_list */
    0, /* sys_roles_rights */
    0, /* sys_roles_pin */
    0, /* sys_roles_permanent */
    3, /* sys_io */
    0, /* sys_io_backup */
    0, /* sys_io_restore */
    0, /* sys_io_factory */
    4, /* sys_update */
    0, /* sys_update_check */
    0, /* sys_update_hmi */
    0, /* sys_update_ctrl */
    0, /* sys_update_rollback */
    4, /* sys_api */
    0, /* sys_api_endpoints */
    0, /* sys_api_token */
    0, /* sys_api_rate */
    0, /* sys_api_clients */
    4, /* sys_language */
    0, /* sys_lang_ru */
    0, /* sys_lang_en */
    0, /* sys_lang_date */
    0, /* sys_lang_units */
    4, /* sys_service */
    0, /* sys_srv_status */
    0, /* sys_srv_temp */
    0, /* sys_srv_logs */
    0, /* sys_srv_reboot */
};

static const uint16_t s_children[] = {
    1,
    2,
    3,
    4,
    6,
    7,
    8,
    9,
    11,
    46,
    70,
    95,
    22,
    25,
    28,
    31,
    34,
    37,
    40,
    43,
    12,
    19,
    20,
    21,
    13,
    14,
    15,
    16,
    17,
    18,
    23,
    24,
    26,
    27,
    29,
    30,
    32,
    33,
    35,
    36,
    38,
    39,
    41,
    42,
    44,
    45,
    47,
    51,
    55,
    60,
    64,
    69,
    48,
    49,
    50,
    52,
    53,
    54,
    56,
    57,
    58,
    59,
    61,
    62,
    63,
    65,
    66,
    67,
    68,
    71,
    72,
    76,
    80,
    84,
    89,
    94,
    73,
    74,
    75,
    77,
    78,
    79,
    81,
    82,
    83,
    85,
    86,
    87,
    88,
    90,
    91,
    92,
    93,
    96,
    101,
    106,
    110,
    115,
    120,
    125,
    97,
    98,
    99,
    100,
    102,
    103,
    104,
    105,
    107,
    108,
    109,
    111,
    112,
    113,
    114,
    116,
    117,
    118,
    119,
    121,
    122,
    123,
    124,
    126,
    127,
    128,
    129,
};

const char *ui_gen_title(ui_gen_screen_t id)
{
    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return "";
    return s_titles[id];
}

const char *ui_gen_id_name(ui_gen_screen_t id)
{
    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return "";
    return s_ids[id];
}

ui_gen_screen_t ui_gen_parent(ui_gen_screen_t id)
{
    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return id;
    int16_t p = s_parent[id];
    return p < 0 ? id : (ui_gen_screen_t)p;
}

int ui_gen_child_count(ui_gen_screen_t id)
{
    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return 0;
    return s_child_count[id];
}

ui_gen_screen_t ui_gen_child(ui_gen_screen_t id, int n)
{
    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return id;
    if (n < 0 || n >= s_child_count[id]) return id;
    return (ui_gen_screen_t)s_children[s_child_start[id] + n];
}

int ui_gen_find(const char *name)
{
    if (!name) return -1;
    for (int i = 0; i < UI_GEN_COUNT; i++) {
        if (strcmp(s_ids[i], name) == 0) return i;
    }
    return -1;
}

lv_obj_t *ui_gen_screen_create(ui_gen_screen_t id,
                               lv_event_cb_t on_select)
{
    (void)on_select;
    lv_obj_t *scr = NULL;
    switch (id) {
        case UI_GEN_HELP: scr = ui_docs_help_create(id); break;
        case UI_GEN_HELP_CURRENT: scr = ui_docs_help_create(id); break;
        case UI_GEN_HELP_GLOSSARY: scr = ui_docs_help_create(id); break;
        case UI_GEN_HELP_SAFETY: scr = ui_docs_help_create(id); break;
        case UI_GEN_HELP_ABOUT: scr = ui_docs_help_create(id); break;
        case UI_GEN_CALCULATORS: scr = ui_docs_calc_create(id); break;
        case UI_GEN_CALC_STRENGTH: scr = ui_docs_calc_create(id); break;
        case UI_GEN_CALC_TEMP: scr = ui_docs_calc_create(id); break;
        case UI_GEN_CALC_FLOW: scr = ui_docs_calc_create(id); break;
        case UI_GEN_CALC_UNITS: scr = ui_docs_calc_create(id); break;
        case UI_GEN_MAIN: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODES: scr = ui_gen_content_create(id); break;
        case UI_GEN_SETTINGS: scr = ui_gen_content_create(id); break;
        case UI_GEN_PARAMS: scr = ui_gen_content_create(id); break;
        case UI_GEN_EQUIPMENT: scr = ui_gen_content_create(id); break;
        case UI_GEN_LIMITS: scr = ui_gen_content_create(id); break;
        case UI_GEN_RECIPE_LOAD: scr = ui_gen_content_create(id); break;
        case UI_GEN_RECIPE_SAVE: scr = ui_gen_content_create(id); break;
        case UI_GEN_RECIPE_IO: scr = ui_gen_content_create(id); break;
        case UI_GEN_ALARMS: scr = ui_gen_content_create(id); break;
        case UI_GEN_JOURNAL: scr = ui_gen_content_create(id); break;
        case UI_GEN_REPORT: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_DISTILLATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_DISTILLATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_DISTILLATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_RECTIFICATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_RECTIFICATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_RECTIFICATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_BEER: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_BEER: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_BEER: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_PVK: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_PVK: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_PVK: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_NBK: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_NBK: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_NBK: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_VACUUM: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_VACUUM: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_VACUUM: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_DOUBLE: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_DOUBLE: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_DOUBLE: scr = ui_gen_content_create(id); break;
        case UI_GEN_MODE_FERMENTATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_DASH_FERMENTATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_CHARTS_FERMENTATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREPARATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_IMPORT: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_IMPORT_FILE: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_IMPORT_CAN: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_IMPORT_VERIFY: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_EQUIPMENT: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_EQ_SCAN: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_EQ_MAP: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_EQ_VERSIONS: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_PROFILES: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_PROF_LIST: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_PROF_NEW: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_PROF_COPY: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_PROF_DELETE: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CALIBRATION: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CAL_TEMP: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CAL_LEVEL: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CAL_ACTUATORS: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CHECK: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CHECK_LIST: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CHECK_VALVES: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CHECK_SEAL: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_CHECK_HEAT: scr = ui_gen_content_create(id); break;
        case UI_GEN_PREP_EXPORT: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAGNOSTICS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_EQUIPMENT: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_TEST: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_TEST_SENSORS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_TEST_ACTUATORS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_TEST_RESULT: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_JOURNAL: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_JOURNAL_EVENTS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_JOURNAL_ALARMS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_JOURNAL_CAN: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_ACTUATORS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_ACT_STATE: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_ACT_MANUAL: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_ACT_LOCKS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_AI: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_AI_STATUS: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_AI_PREDICT: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_AI_LOG: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_AI_UPDATE: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_NETWORK: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_NET_CAN: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_NET_WIFI: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_NET_API: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_NET_PING: scr = ui_gen_content_create(id); break;
        case UI_GEN_DIAG_EXPORT: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYSTEM: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_INTERFACE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UI_THEME: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UI_BRIGHTNESS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UI_FONT: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UI_INPUT: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_ROLES: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_ROLES_LIST: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_ROLES_RIGHTS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_ROLES_PIN: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_ROLES_PERMANENT: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_IO: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_IO_BACKUP: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_IO_RESTORE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_IO_FACTORY: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UPDATE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UPDATE_CHECK: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UPDATE_HMI: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UPDATE_CTRL: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_UPDATE_ROLLBACK: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_API: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_API_ENDPOINTS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_API_TOKEN: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_API_RATE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_API_CLIENTS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_LANGUAGE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_LANG_RU: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_LANG_EN: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_LANG_DATE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_LANG_UNITS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_SERVICE: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_SRV_STATUS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_SRV_TEMP: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_SRV_LOGS: scr = ui_gen_content_create(id); break;
        case UI_GEN_SYS_SRV_REBOOT: scr = ui_gen_content_create(id); break;
        default: scr = ui_gen_content_create(UI_GEN_MAIN); break;
    }
    if (scr) {
        static hmi_screen_id_t s_prev2 = HMI_SCR_NONE;
        static hmi_screen_id_t s_prev1 = HMI_SCR_NONE;
        static uint32_t s_obs = 0;
        hmi_screen_id_t cur = (hmi_screen_id_t)id;
        hmi_predictor_observe(s_prev2, s_prev1, cur);
        s_prev2 = s_prev1;
        s_prev1 = cur;
        if ((++s_obs % 10U) == 0U) {
            hmi_predictor_train_tick();
        }
        lv_scr_load(scr);
    }
    return scr;
}

void ui_gen_clock_tick(void)
{
    ui_fut_clock_tick();
}

void ui_gen_clock_set_epoch(uint32_t epoch)
{
    ui_fut_clock_set_epoch(epoch);
}

static void gen_overlay_cb(void *ud)
{
    int which = (int)(intptr_t)ud;
    ui_nav_show((ui_target_t){ UI_TARGET_GEN,
        (uint16_t)(which == 0 ? UI_GEN_HELP : UI_GEN_CALCULATORS) });
}

void ui_gen_init_overlays(void)
{
    ui_fut_set_overlay_cb(gen_overlay_cb);
}
