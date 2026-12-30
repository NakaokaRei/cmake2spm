cmake_minimum_required(VERSION 4.5)
project(ConfiguredSourceSDK LANGUAGES C)
set(ANSWER 42 CACHE STRING "Configured answer")
configure_file(sdk.c.in "${CMAKE_CURRENT_BINARY_DIR}/generated/sdk.c" @ONLY)
configure_file(sdk.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/sdk.h" @ONLY)
add_library(ConfiguredSourceSDK STATIC "${CMAKE_CURRENT_BINARY_DIR}/generated/sdk.c"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/sdk.h")
target_include_directories(ConfiguredSourceSDK PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
