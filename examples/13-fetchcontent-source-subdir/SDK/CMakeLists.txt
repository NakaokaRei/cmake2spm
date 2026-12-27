cmake_minimum_required(VERSION 4.5)
project(HashSDK LANGUAGES C)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(XXHASH_BUILD_XXHSUM OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(hash_vendor
 URL https://codeload.github.com/Cyan4973/xxHash/tar.gz/refs/tags/v0.8.3
 URL_HASH SHA256=aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80
 SOURCE_SUBDIR cmake_unofficial)
FetchContent_MakeAvailable(hash_vendor)
add_library(HashSDK STATIC src/HashSDK.c)
target_include_directories(HashSDK PUBLIC include)
target_link_libraries(HashSDK PRIVATE xxHash::xxhash)
