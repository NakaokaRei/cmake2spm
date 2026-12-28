cmake_minimum_required(VERSION 4.5)
project(MultiJSON LANGUAGES C)
include(FetchContent)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(ENABLE_PUBLIC_SYMBOLS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ENABLE_CJSON_TEST OFF CACHE BOOL "" FORCE)
set(ENABLE_CUSTOM_COMPILER_FLAGS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(json_vendor
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG c859b25da02955fef659d658b8f324b5cde87be3
    GIT_SUBMODULES "" GIT_SUBMODULES_RECURSE FALSE
)
FetchContent_MakeAvailable(json_vendor)
add_library(Alpha STATIC alpha/src/Alpha.c)
target_include_directories(Alpha PUBLIC alpha/include PRIVATE "${json_vendor_SOURCE_DIR}")
target_link_libraries(Alpha PRIVATE cjson)
add_library(Beta STATIC beta/src/Beta.c)
target_include_directories(Beta PUBLIC beta/include PRIVATE "${json_vendor_SOURCE_DIR}")
target_link_libraries(Beta PRIVATE cjson)
