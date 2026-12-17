idf_component_register(SRCS "catalog.cpp" "request.cpp" "parser.cpp" "decoder.cpp" INCLUDE_DIRS "include" REQUIRES brvd_core)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB})
