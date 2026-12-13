cmake_minimum_required(VERSION 3.5)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
add_compile_options("-Wno-attributes")

# Единый источник истины для кадров CAN HMI.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/wifi_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/../components/esp_sqlite3"
)

# Версия HMI-панели для esp_app_desc/OTA берётся из VERSION.json (hmi.version),
# чтобы строка версии в логе и OTA не отставала от контроллера.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../VERSION.json" HMI_VERSION_JSON)
string(REGEX MATCH "\"hmi\"[^}]*\"version\"[ \t\r\n]*:[ \t\r\n]*\"([^\"]+)\""
       HMI_VERSION_MATCH "${HMI_VERSION_JSON}")
if(HMI_VERSION_MATCH)
    set(PROJECT_VER "${CMAKE_MATCH_1}")
else()
    message(WARNING "VERSION.json: hmi.version не найден, PROJECT_VER = 0.0.0")
    set(PROJECT_VER "0.0.0")
endif()

project(hmi_panel)
