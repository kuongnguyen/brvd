idf_component_register(SRCS "app_main.cpp" INCLUDE_DIRS "." REQUIRES brvd_app)
include("${PROJECT_DIR}/config/cpp17.cmake")
brvd_cpp17(${COMPONENT_LIB} SDK)
