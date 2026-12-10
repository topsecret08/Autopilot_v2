idf_component_register(
    SRCS
        "main.c"
        "hmi_can.c"
        "hmi_storage.c"
        "hmi_data_store.c"
        "hmi_data_service.c"
        "hmi_upload_contract.c"
        "hmi_wifi.c"
        "hmi_wifi_reserve.c"
        "hmi_link_cfg.c"
        "hmi_telemetry.c"
        "ai/screen_registry.c"
        "ai/page_predictor.c"
        "ui/ui_futuristic.c"
        "ui/ui_generated.c"
        "ui/ui_gen_content.c"
        "ui/ui_custom_layout.c"
        "ui/ui_nav.c"
        "ui/ui_gestures.c"
        "ui/ui_docs.c"
        "ui/fonts/cyr_12.c"
        "ui/fonts/cyr_14.c"
        "ui/fonts/cyr_16.c"
        "ui/fonts/cyr_18.c"
        "ui/fonts/cyr_20.c"
        "ui/fonts/cyr_24.c"
        "ui/fonts/cyr_28.c"
        "ui/fonts/cyr_32.c"
        "../components/waveshare_rgb_lcd_port.c"
    INCLUDE_DIRS
        "."
        "ui"
        "ui/fonts"
        "ai"
        "../components"
    REQUIRES
        driver
        app_update
        can_hmi
        wifi_hmi
        esp_app_format
        esp_event
        esp_http_server
        esp_lcd
        esp_timer
        esp_pm
        esp_wifi
        esp_netif
        fatfs
        json
        nvs_flash
        sdmmc
        esp_sqlite3
        lvgl
        esp_lcd_touch
        esp_lcd_touch_gt911
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)

# Сгенерированные кириллические шрифты содержат в комментариях примеры глифов
# U+202D/U+202E — GCC ругается [-Wbidi-chars]. Файлы генерируемые, данные
# проверенные, поэтому для них предупреждение отключаем.
set_source_files_properties(
    "ui/fonts/cyr_12.c" "ui/fonts/cyr_14.c" "ui/fonts/cyr_16.c"
    "ui/fonts/cyr_18.c" "ui/fonts/cyr_20.c" "ui/fonts/cyr_24.c"
    "ui/fonts/cyr_28.c" "ui/fonts/cyr_32.c"
    PROPERTIES COMPILE_OPTIONS "-Wno-bidi-chars")

idf_build_get_property(build_components BUILD_COMPONENTS)
if("lvgl" IN_LIST build_components)
    idf_component_get_property(lvgl_lib lvgl COMPONENT_LIB)
elseif("lvgl__lvgl" IN_LIST build_components)
    idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
endif()

if(lvgl_lib)
    target_compile_options(${lvgl_lib} PRIVATE -Wno-format)
endif()
