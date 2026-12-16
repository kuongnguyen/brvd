idf_component_register(
    SRCS "ble_manager.cpp" "device_manager.cpp" "elm_init.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_hosted nvs_flash bt freertos brvd_obd
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
