cmake_minimum_required(VERSION 3.16)
project(automatika_host_tests C)

set(MAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../../main")
set(HMI_MAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../../firmware_hmi_project/main")

add_executable(automatika_host_tests
    test_main.c
    test_logic_extra.c
    "${HMI_MAIN_DIR}/hmi_upload_contract.c"
)
target_include_directories(automatika_host_tests PRIVATE
    "${MAIN_DIR}"
    "${MAIN_DIR}/control"
    "${MAIN_DIR}/core"
    "${MAIN_DIR}/web"
    "${MAIN_DIR}/ota"
    "${HMI_MAIN_DIR}"
)
target_compile_options(automatika_host_tests PRIVATE -Wall -Wextra -Werror)
if(UNIX)
    target_link_libraries(automatika_host_tests PRIVATE m)
endif()

enable_testing()
add_test(NAME logic COMMAND automatika_host_tests)
