cmake_minimum_required(VERSION 3.22)
project(brvd_host LANGUAGES CXX)
enable_testing()
set(ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
file(STRINGS "${ROOT}/VERSION" PROJECT_VER LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ROOT}/VERSION")
configure_file("${ROOT}/config/version.hpp.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/brvd/version_generated.hpp" @ONLY)
include("${ROOT}/config/cpp17.cmake")
add_library(brvd_portable
    "${ROOT}/components/brvd_core/core.cpp"
    "${ROOT}/components/brvd_board/board.cpp"
    "${ROOT}/components/brvd_obd/request.cpp"
    "${ROOT}/components/brvd_obd/parser.cpp"
    "${ROOT}/components/brvd_obd/decoder.cpp"
    "${ROOT}/components/brvd_telemetry/telemetry.cpp"
    "${ROOT}/components/brvd_simulator/simulator.cpp"
    "${ROOT}/components/brvd_app/application.cpp"
    "${ROOT}/components/brvd_app/scenarios.cpp")
foreach(component core board obd telemetry simulator app platform)
    target_include_directories(brvd_portable PUBLIC "${ROOT}/components/brvd_${component}/include")
endforeach()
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
foreach(test allowlist framing fragmentation tokens malformed overflow correspondence decoder freshness validity)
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
