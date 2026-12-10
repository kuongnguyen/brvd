function(brvd_cpp17 target)
    set_target_properties(${target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    target_compile_options(${target} PRIVATE -Wall -Wextra)
    # SDK-facing adapters include ESP-IDF's intentional GNU header extensions.
    # Portable production sources are also checked strictly in the host build.
    if(NOT "${ARGV1}" STREQUAL "SDK")
        target_compile_options(${target} PRIVATE -pedantic)
    endif()
    # IDF appends its default dialect as a compile option after CMake's
    # CXX_STANDARD flag. Override only this application's component target.
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-std=c++17>")
endfunction()
