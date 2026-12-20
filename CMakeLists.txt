cmake_minimum_required(VERSION 3.22)
option(BRVD_GRAPHITE_FIRMWARE "Build the Graphite Automotive firmware" OFF)
if(BRVD_GRAPHITE_FIRMWARE)
    # Keep generated Graphite configuration separate from the default simulator build.
    # Listed in override order: base -> p22b -> p23 -> p24 -> p252 -> ux5.
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
    set(SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/config/sdkconfig.p22b.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/config/sdkconfig.p23.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/config/sdkconfig.p24.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/config/sdkconfig.p252.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/config/sdkconfig.ux5.defaults")
    list(APPEND EXTRA_COMPONENT_DIRS
        "${CMAKE_CURRENT_LIST_DIR}/diagnostics/brvd_display"
        "${CMAKE_CURRENT_LIST_DIR}/build-p17-deps/src/lvgl-9.4.0"
        "${CMAKE_CURRENT_LIST_DIR}/firmware/brvd_ble"
        "${CMAKE_CURRENT_LIST_DIR}/firmware/brvd_log"
        "${CMAKE_CURRENT_LIST_DIR}/firmware/brvd_wifi")
endif()
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/VERSION" PROJECT_VER LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/VERSION")
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(BRVD_GRAPHITE_FIRMWARE ${BRVD_GRAPHITE_FIRMWARE})
project(brvd)
