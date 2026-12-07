cmake_minimum_required(VERSION 3.5)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
add_compile_options("-Wno-attributes")

# Единый источник истины для кадров CAN HMI.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/wifi_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/../components/esp_sqlite3"
)

# Версия HMI-панели для esp_app_desc/OTA; синхронизирована с VERSION.json (hmi.version).
set(PROJECT_VER "2.2.0-hmi7")

project(hmi_panel)
