cmake_minimum_required(VERSION 3.22)
project(brvd_host LANGUAGES CXX)
enable_testing()
add_executable(brvd_display_mapping_tests display_mapping.cpp)
set_target_properties(brvd_display_mapping_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
add_test(NAME display_mapping COMMAND brvd_display_mapping_tests)
set(ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")

# Compile the production BLE manager against the host test doubles for ESP-IDF.
set(BLE_TEST_INCLUDES "${CMAKE_CURRENT_BINARY_DIR}/ble_test_includes")
foreach(header freertos/FreeRTOS.h freertos/task.h esp_log.h esp_timer.h nvs.h nvs_flash.h
               nimble/nimble_npl.h nimble/nimble_port.h nimble/nimble_port_freertos.h
               host/ble_hs.h host/ble_gap.h host/ble_gatt.h host/ble_uuid.h
               host/ble_hs_id.h host/util/util.h
               services/gap/ble_svc_gap.h services/gatt/ble_svc_gatt.h
               os/os_mbuf.h)
    file(GENERATE OUTPUT "${BLE_TEST_INCLUDES}/${header}"
        CONTENT "#include \"ble_registry_test_platform.hpp\"\n")
endforeach()
file(STRINGS "${ROOT}/VERSION" PROJECT_VER LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ROOT}/VERSION")
configure_file("${ROOT}/config/version.hpp.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/brvd/version_generated.hpp" @ONLY)
include("${ROOT}/config/cpp17.cmake")
add_library(brvd_portable
    "${ROOT}/components/brvd_core/core.cpp"
    "${ROOT}/components/brvd_board/board.cpp"
    "${ROOT}/components/brvd_obd/catalog.cpp"
    "${ROOT}/components/brvd_obd/request.cpp"
    "${ROOT}/components/brvd_obd/parser.cpp"
    "${ROOT}/components/brvd_obd/decoder.cpp"
    "${ROOT}/components/brvd_telemetry/telemetry.cpp"
    "${ROOT}/components/brvd_telemetry/derived.cpp"
    "${ROOT}/components/brvd_telemetry/journeys.cpp"
    "${ROOT}/components/brvd_simulator/simulator.cpp"
    "${ROOT}/components/brvd_app/application.cpp"
    "${ROOT}/components/brvd_app/scenarios.cpp")
foreach(component core board obd telemetry simulator app platform)
    target_include_directories(brvd_portable PUBLIC "${ROOT}/components/brvd_${component}/include")
endforeach()
add_executable(brvd_extended_tests extended_tests.cpp)
target_link_libraries(brvd_extended_tests PRIVATE brvd_portable)
brvd_cpp17(brvd_extended_tests)
foreach(test catalog allowlist decode readiness isotp telemetry derived dtc)
    add_test(NAME ux5_${test} COMMAND brvd_extended_tests ${test})
endforeach()
add_executable(brvd_graphite_model_tests graphite_model_tests.cpp "${ROOT}/ui/graphite/model.cpp")
target_include_directories(brvd_graphite_model_tests PRIVATE "${ROOT}/ui/graphite" "${ROOT}/desktop")
target_link_libraries(brvd_graphite_model_tests PRIVATE brvd_portable)
brvd_cpp17(brvd_graphite_model_tests)
foreach(test formatting readiness unavailable vin badges alert_levels alert_hysteresis alert_cold alert_config trip_extremes journey_record journey_history journey_model health)
    add_test(NAME ux5_model_${test} COMMAND brvd_graphite_model_tests ${test})
endforeach()
add_executable(brvd_ble_registry_tests ble_registry_tests.cpp
    "${ROOT}/firmware/brvd_ble/ble_manager.cpp"
    "${ROOT}/firmware/brvd_ble/elm_init.cpp")
target_include_directories(brvd_ble_registry_tests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}" "${BLE_TEST_INCLUDES}" "${ROOT}/firmware/brvd_ble")
target_link_libraries(brvd_ble_registry_tests PRIVATE brvd_portable)
set_target_properties(brvd_ble_registry_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
add_test(NAME G6_ble_registry COMMAND brvd_ble_registry_tests)

add_executable(brvd_ble_gatt_tests ble_gatt_tests.cpp
    "${ROOT}/firmware/brvd_ble/ble_manager.cpp"
    "${ROOT}/firmware/brvd_ble/device_manager.cpp"
    "${ROOT}/firmware/brvd_ble/elm_init.cpp"
    "${ROOT}/firmware/brvd_ble/live_poller.cpp")
target_include_directories(brvd_ble_gatt_tests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}" "${BLE_TEST_INCLUDES}" "${ROOT}/firmware/brvd_ble")
target_link_libraries(brvd_ble_gatt_tests PRIVATE brvd_portable)
set_target_properties(brvd_ble_gatt_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(brvd_ble_gatt_tests PRIVATE -Wall -Wextra)
add_test(NAME G7_ble_gatt COMMAND brvd_ble_gatt_tests)

set(WIFI_TEST_INCLUDES "${CMAKE_CURRENT_BINARY_DIR}/wifi_test_includes")
foreach(header freertos/FreeRTOS.h freertos/task.h esp_err.h esp_event.h esp_heap_caps.h
               esp_log.h esp_netif.h esp_netif_sntp.h esp_wifi.h nvs.h nvs_flash.h)
    file(GENERATE OUTPUT "${WIFI_TEST_INCLUDES}/${header}"
        CONTENT "#include \"wifi_test_platform.hpp\"\n")
endforeach()
add_executable(brvd_wifi_tests wifi_tests.cpp
    "${ROOT}/firmware/brvd_wifi/network_manager.cpp"
    "${ROOT}/firmware/brvd_wifi/wifi_manager.cpp")
target_include_directories(brvd_wifi_tests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}" "${WIFI_TEST_INCLUDES}"
    "${ROOT}/firmware/brvd_wifi" "${ROOT}/firmware/brvd_ble")
target_link_libraries(brvd_wifi_tests PRIVATE brvd_portable)
set_target_properties(brvd_wifi_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(brvd_wifi_tests PRIVATE -Wall -Wextra)
add_test(NAME ux5_wifi_manager COMMAND brvd_wifi_tests)

add_executable(brvd_scenarios scenarios_main.cpp)
target_link_libraries(brvd_scenarios PRIVATE brvd_portable)
brvd_cpp17(brvd_scenarios)
foreach(number RANGE 1 10)
    if(number LESS 10)
        set(id "S0${number}")
    else()
        set(id "S${number}")
    endif()
    add_test(NAME ${id} COMMAND brvd_scenarios ${id})
endforeach()
add_test(NAME determinism COMMAND brvd_scenarios --determinism)
add_executable(brvd_protocol_tests protocol_tests.cpp)
target_link_libraries(brvd_protocol_tests PRIVATE brvd_portable)
brvd_cpp17(brvd_protocol_tests)
foreach(test allowlist framing fragmentation tokens malformed overflow correspondence decoder freshness validity can_headers)
    add_test(NAME ${test} COMMAND brvd_protocol_tests ${test})
endforeach()
target_include_directories(brvd_portable PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
brvd_cpp17(brvd_portable)
target_compile_options(brvd_portable PRIVATE -fno-exceptions -fno-rtti)
add_executable(brvd_tests smoke.cpp)
target_link_libraries(brvd_tests PRIVATE brvd_portable)
brvd_cpp17(brvd_tests)
foreach(test version_board lifecycle clock transport)
    add_test(NAME ${test} COMMAND brvd_tests ${test})
endforeach()
