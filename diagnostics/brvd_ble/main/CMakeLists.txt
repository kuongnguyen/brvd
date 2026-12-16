idf_component_register(
    SRCS "ble_main.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_hosted nvs_flash bt
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)

# ESP-Hosted C initializer compatibility with C++17
target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-error=missing-field-initializers
)
