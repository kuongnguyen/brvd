idf_component_register(
    SRCS "ble_manager.cpp" "device_manager.cpp" "elm_init.cpp" "live_poller.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_hosted nvs_flash bt freertos esp_timer brvd_obd brvd_app
)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
