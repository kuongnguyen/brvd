idf_component_register(SRCS "application.cpp" "scenarios.cpp" "firmware.cpp" INCLUDE_DIRS "include"
    REQUIRES brvd_core brvd_board brvd_platform brvd_obd brvd_telemetry brvd_simulator log freertos)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
