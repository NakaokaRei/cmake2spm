cmake_minimum_required(VERSION 4.5)
project(ConfiguredCpp LANGUAGES CXX)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF) # Ordinary headers, not named C++ modules.
set(ANSWER 42)
configure_file(templates/value.hpp.in generated/value.hpp @ONLY)
configure_file(templates/value.cpp.in generated/value.cpp @ONLY)
add_library(ConfiguredCpp STATIC
    "${CMAKE_CURRENT_BINARY_DIR}/generated/value.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/value.hpp")
target_include_directories(ConfiguredCpp PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_target_properties(ConfiguredCpp PROPERTIES
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
