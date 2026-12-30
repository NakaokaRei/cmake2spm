cmake_minimum_required(VERSION 4.5)
project(MultiFileSetSDK LANGUAGES CXX)
add_library(MultiFileSetSDK STATIC src/value.cpp)
set_target_properties(MultiFileSetSDK PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
set(SDK_VALUE 40)
configure_file(config/Config.h.in generated/SDK/Config.h @ONLY)
target_sources(MultiFileSetSDK PUBLIC
    FILE_SET api TYPE HEADERS BASE_DIRS include FILES include/SDK/API.hpp
    FILE_SET compatibility_headers TYPE HEADERS BASE_DIRS compatibility FILES compatibility/SDK/Compat.hpp
    FILE_SET generated_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/generated"
        FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/SDK/Config.h")
target_sources(MultiFileSetSDK PRIVATE
    FILE_SET implementation_headers TYPE HEADERS BASE_DIRS private FILES private/Detail.hpp)
install(TARGETS MultiFileSetSDK ARCHIVE DESTINATION lib
    FILE_SET api DESTINATION include
    FILE_SET compatibility_headers DESTINATION include
    FILE_SET generated_headers DESTINATION include)
