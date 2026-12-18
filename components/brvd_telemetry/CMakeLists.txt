idf_component_register(SRCS "telemetry.cpp" "derived.cpp" "journeys.cpp" INCLUDE_DIRS "include" REQUIRES brvd_core brvd_obd)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB})
