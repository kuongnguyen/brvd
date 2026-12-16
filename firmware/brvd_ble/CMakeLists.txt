idf_component_register(
    SRCS "ble_manager.cpp" "device_manager.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_hosted nvs_flash bt freertos
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
