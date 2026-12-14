# Build properties also reach IDF's separate early dependency scan.
idf_build_get_property(brvd_diagnostic BRVD_BOOT_MEMORY_DIAGNOSTIC)
idf_build_get_property(brvd_display_diagnostic BRVD_DISPLAY_TOUCH_DIAGNOSTIC)
if(brvd_display_diagnostic)
    idf_component_register(SRCS "display_main.cpp" INCLUDE_DIRS "." REQUIRES brvd_display)
elseif(brvd_diagnostic)
    idf_component_register(SRCS "memory_diagnostic.cpp" INCLUDE_DIRS "."
        REQUIRES esp_app_format esp_hw_support esp_psram heap spi_flash freertos esp_system log)
else()
    idf_component_register(SRCS "app_main.cpp" INCLUDE_DIRS "." REQUIRES brvd_app)
endif()
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
