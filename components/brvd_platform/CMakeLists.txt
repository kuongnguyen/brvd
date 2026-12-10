idf_component_register(SRCS "esp_clock.cpp" INCLUDE_DIRS "include" REQUIRES brvd_core esp_timer)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
