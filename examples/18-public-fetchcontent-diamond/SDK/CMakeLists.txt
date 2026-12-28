cmake_minimum_required(VERSION 4.5)
project(MultiJSON LANGUAGES C)
include(FetchContent)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(ENABLE_PUBLIC_SYMBOLS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ENABLE_CJSON_TEST OFF CACHE BOOL "" FORCE)
set(ENABLE_CUSTOM_COMPILER_FLAGS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(json_vendor
    URL https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19
    URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562
)
FetchContent_MakeAvailable(json_vendor)
add_library(Alpha STATIC alpha/src/Alpha.c)
target_include_directories(Alpha PUBLIC alpha/include PRIVATE "${json_vendor_SOURCE_DIR}")
target_link_libraries(Alpha PRIVATE cjson)
add_library(Beta STATIC beta/src/Beta.c)
target_include_directories(Beta PUBLIC beta/include)
target_link_libraries(Beta PUBLIC Alpha)

add_library(Gamma STATIC gamma/src/Gamma.c)
target_include_directories(Gamma PUBLIC gamma/include)
target_link_libraries(Gamma PUBLIC Beta)

add_library(Delta STATIC delta/src/Delta.c)
target_include_directories(Delta PUBLIC delta/include)
target_link_libraries(Delta PUBLIC Alpha)

add_library(Omega STATIC omega/src/Omega.c)
target_include_directories(Omega PUBLIC omega/include)
target_link_libraries(Omega PUBLIC Gamma Delta)
