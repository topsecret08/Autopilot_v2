cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Версия приложения для esp_app_desc/OTA берётся из VERSION.json
# (controller.version), чтобы не отставать от релиза.
file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION.json" APP_VERSION_JSON)
string(REGEX MATCH "\"controller\"[^}]*\"version\"[ \t\r\n]*:[ \t\r\n]*\"([^\"]+)\""
       APP_VERSION_MATCH "${APP_VERSION_JSON}")
if(APP_VERSION_MATCH)
    set(PROJECT_VER "${CMAKE_MATCH_1}")
    string(REGEX REPLACE "^[vV]" "" PROJECT_VER "${PROJECT_VER}")
else()
    message(WARNING "VERSION.json: controller.version не найден, PROJECT_VER = 0.0.0")
    set(PROJECT_VER "0.0.0")
endif()

# Общий CAN-протокол подключается к контроллеру и HMI без submodules.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/protocol/can_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/protocol/wifi_hmi"
)

project(autopilot_v2)
