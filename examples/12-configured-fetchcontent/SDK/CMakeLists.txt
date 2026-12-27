cmake_minimum_required(VERSION 4.5)
project(JSONXMLSDK LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ENABLE_CJSON_TEST OFF CACHE BOOL "" FORCE)
set(ENABLE_CUSTOM_COMPILER_FLAGS OFF CACHE BOOL "" FORCE)
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(json_vendor
    URL https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19
    URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562
)
FetchContent_Declare(pugi_vendor
    URL https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15
    URL_HASH SHA256=b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb
)
FetchContent_MakeAvailable(json_vendor pugi_vendor)
# The C++ driver implicitly links the native math library on Unix.
# Preserve the dependency when SwiftPM links the XMLSDK product alone.
if(UNIX)
 target_link_libraries(pugixml-static PRIVATE m)
endif()
add_library(JSONSDK STATIC json/src/JSONSDK.c)
target_include_directories(JSONSDK PUBLIC json/include PRIVATE "${json_vendor_SOURCE_DIR}")
target_link_libraries(JSONSDK PRIVATE cjson)
add_library(XMLSDK STATIC xml/src/XMLSDK.cpp)
target_include_directories(XMLSDK PUBLIC xml/include)
target_link_libraries(XMLSDK PRIVATE pugixml::static)
