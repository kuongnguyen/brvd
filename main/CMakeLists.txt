idf_component_register(SRCS "app_main.cpp" INCLUDE_DIRS "." REQUIRES log esp_app_format)
set_target_properties(${COMPONENT_LIB} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
