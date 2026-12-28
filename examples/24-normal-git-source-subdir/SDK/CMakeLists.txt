cmake_minimum_required(VERSION 4.5)
project(HashSDK LANGUAGES C)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(XXHASH_BUILD_XXHSUM OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(hash_vendor
 GIT_REPOSITORY https://github.com/Cyan4973/xxHash.git
 GIT_TAG e626a72bc2321cd320e953a0ccf1584cad60f363
 GIT_SUBMODULES "" GIT_SUBMODULES_RECURSE FALSE
 SOURCE_SUBDIR cmake_unofficial)
FetchContent_MakeAvailable(hash_vendor)
add_library(HashSDK STATIC src/HashSDK.c)
target_include_directories(HashSDK PUBLIC include)
target_link_libraries(HashSDK PRIVATE xxHash::xxhash)
