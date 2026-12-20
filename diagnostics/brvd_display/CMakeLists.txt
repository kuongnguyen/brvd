idf_build_get_property(brvd_graphite BRVD_GRAPHITE_FIRMWARE)
set(display_sources "display_board.cpp" "panel_commands.c")
set(display_includes ".")
set(display_requires esp_lcd esp_driver_i2c esp_driver_ledc esp_driver_gpio esp_hw_support
        esp_psram esp_timer esp_app_format heap freertos log
        espressif__esp_lcd_st7701 espressif__esp_lcd_touch_gt911 espressif__esp_lcd_touch
        lvgl-9.4.0)
if(brvd_graphite)
    include("${PROJECT_DIR}/ui/graphite/sources.cmake")
    list(APPEND display_sources ${BRVD_GRAPHITE_MODEL_SOURCES} ${BRVD_GRAPHITE_VIEW_SOURCES})
    list(APPEND display_includes "${PROJECT_DIR}/ui/graphite")
    list(APPEND display_requires brvd_app)
endif()
idf_component_register(SRCS ${display_sources} INCLUDE_DIRS ${display_includes} REQUIRES ${display_requires})
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
