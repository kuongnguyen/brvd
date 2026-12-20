# Build properties also reach IDF's separate early dependency scan.
idf_build_get_property(brvd_graphite BRVD_GRAPHITE_FIRMWARE)
if(brvd_graphite)
    idf_component_register(SRCS "graphite_main.cpp" "bluetooth_graphite_view.cpp" "wifi_graphite_view.cpp"
        INCLUDE_DIRS "." REQUIRES brvd_display brvd_ble brvd_wifi brvd_log nvs_flash)
else()
    idf_component_register(SRCS "app_main.cpp" INCLUDE_DIRS "." REQUIRES brvd_app)
endif()
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
