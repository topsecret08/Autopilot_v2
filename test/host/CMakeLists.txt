cmake_minimum_required(VERSION 3.16)
project(autopilot_host_tests C)

set(MAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../../main")
set(HMI_MAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../../firmware_hmi_project/main")

add_executable(autopilot_host_tests
    test_main.c
    test_logic_extra.c
    "${HMI_MAIN_DIR}/hmi_upload_contract.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../protocol/wifi_hmi/wifi_hmi_proto.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../main/control/profile_logic.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../main/control/ota_chunk_logic.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../main/web/hmi_data_caps.c"
)
target_include_directories(autopilot_host_tests PRIVATE
    "${MAIN_DIR}"
    "${MAIN_DIR}/control"
    "${MAIN_DIR}/core"
    "${MAIN_DIR}/hal"
    "${MAIN_DIR}/web"
    "${MAIN_DIR}/ota"
    "${HMI_MAIN_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/../../protocol"
)
target_compile_options(autopilot_host_tests PRIVATE -Wall -Wextra -Werror)
if(UNIX)
    target_link_libraries(autopilot_host_tests PRIVATE m)
endif()

add_executable(autopilot_captive_dns_test
    test_captive_dns.c
    "${MAIN_DIR}/net/captive_dns_logic.c"
)
target_include_directories(autopilot_captive_dns_test PRIVATE
    "${MAIN_DIR}/net"
)
target_compile_options(autopilot_captive_dns_test PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_test(NAME logic COMMAND autopilot_host_tests)
add_test(NAME captive_dns COMMAND autopilot_captive_dns_test)
