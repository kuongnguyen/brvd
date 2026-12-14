idf_component_register(SRCS "display_board.cpp" "display_diagnostic.cpp" "panel_commands.c"
    INCLUDE_DIRS "."
    REQUIRES esp_lcd esp_driver_i2c esp_driver_ledc esp_driver_gpio esp_hw_support
        esp_psram esp_timer esp_app_format heap freertos log
        espressif__esp_lcd_st7701 espressif__esp_lcd_touch_gt911 espressif__esp_lcd_touch
        lvgl-9.4.0)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
