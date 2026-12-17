idf_component_register(
    SRCS "vgate_logger.cpp"
    INCLUDE_DIRS "."
    REQUIRES espressif__esp_tinyusb fatfs wear_levelling esp_partition freertos log esp_timer
)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
