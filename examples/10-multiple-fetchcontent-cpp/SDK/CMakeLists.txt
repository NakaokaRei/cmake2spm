cmake_minimum_required(VERSION 4.5)
project(MultiPugi LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(pugi_vendor
 URL https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15
 URL_HASH SHA256=b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb
)
FetchContent_MakeAvailable(pugi_vendor)
# The C++ compiler driver normally supplies the math library on Unix.
# Declare it on the target so non-C++ drivers (including swiftc) link it too.
if(UNIX)
 target_link_libraries(pugixml-static PRIVATE m)
endif()
foreach(t Alpha Beta)
 add_library(${t} STATIC src/${t}.cpp)
 target_include_directories(${t} PUBLIC include/${t})
 target_link_libraries(${t} PRIVATE pugixml::static)
endforeach()
