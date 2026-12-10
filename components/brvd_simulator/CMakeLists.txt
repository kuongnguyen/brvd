idf_component_register(SRCS "simulator.cpp" INCLUDE_DIRS "include" REQUIRES brvd_obd brvd_platform)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB})
