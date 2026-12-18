idf_component_register(
    SRCS "wifi_manager.cpp" "network_manager.cpp" "wifi_init_c.c"
    INCLUDE_DIRS "."
    REQUIRES esp_hosted esp_wifi esp_netif esp_event nvs_flash heap freertos log esp_timer brvd_ble
)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
