cmake_minimum_required(VERSION 4.5)
project(NestedSDK LANGUAGES C)
include(FetchContent)
FetchContent_Declare(tiny_vendor
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/tiny"
    SOURCE_SUBDIR cmake
)
FetchContent_MakeAvailable(tiny_vendor)
add_library(NestedSDK STATIC src/NestedSDK.c)
target_include_directories(NestedSDK PUBLIC include)
target_link_libraries(NestedSDK PRIVATE TinyValue)
