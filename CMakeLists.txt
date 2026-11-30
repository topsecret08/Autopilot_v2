cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Общий CAN-протокол подключается к контроллеру и HMI без submodules.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/protocol/can_hmi")

# IDF 5.x всё ещё содержит legacy wifi_provisioning; новый компонент
# espressif/network_provisioning приходит из Component Manager.
# (Встроенный mqtt в IDF 5.x оставляем: в IDF 6.x его уже нет.)
set(EXCLUDE_COMPONENTS wifi_provisioning)

project(automatika_v2)
