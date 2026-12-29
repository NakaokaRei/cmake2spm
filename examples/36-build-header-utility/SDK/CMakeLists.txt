cmake_minimum_required(VERSION 4.5)
project(GeneratedSDK LANGUAGES C)
set(header "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")
add_custom_command(OUTPUT "${header}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND "${CMAKE_COMMAND}" "-DHEADER=${header}" -P "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake")
add_custom_target(generate_version DEPENDS "${header}")
add_library(GeneratedSDK STATIC fixture.c "${header}")
target_include_directories(GeneratedSDK PUBLIC include PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(GeneratedSDK generate_version)
