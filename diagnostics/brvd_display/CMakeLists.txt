idf_build_get_property(brvd_drive_focus BRVD_DRIVE_FOCUS_FIRMWARE)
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
elseif(brvd_drive_focus)
    set(numeric_font "${CMAKE_CURRENT_BINARY_DIR}/brvd_numeric_120.c")
    list(APPEND display_sources "${PROJECT_DIR}/ui/drive_focus/view.cpp"
        "${PROJECT_DIR}/ui/drive_focus/presenter.cpp" "${numeric_font}")
    list(APPEND display_includes "${PROJECT_DIR}/ui/drive_focus")
    list(APPEND display_requires brvd_app)
else()
    list(APPEND display_sources "display_diagnostic.cpp")
endif()
idf_component_register(SRCS ${display_sources} INCLUDE_DIRS ${display_includes} REQUIRES ${display_requires})
if(brvd_drive_focus)
    idf_build_get_property(brvd_python PYTHON)
    add_custom_command(OUTPUT "${numeric_font}"
        COMMAND "${brvd_python}" -B "${PROJECT_DIR}/tools/p17-font.py"
            "${PROJECT_DIR}/build-p17-deps/src/lvgl-9.4.0/src/font/lv_font_montserrat_48.c" "${numeric_font}"
        DEPENDS "${PROJECT_DIR}/tools/p17-font.py"
            "${PROJECT_DIR}/build-p17-deps/src/lvgl-9.4.0/src/font/lv_font_montserrat_48.c")
endif()
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
