cmake_minimum_required(VERSION 4.5)
if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Native architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
endif()
project(DefaultAppleArchives LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Vendor::pugixml STATIC IMPORTED)
set_target_properties(Vendor::pugixml PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/lib/macosx/libpugixml.a"
    SYSTEM FALSE)
target_sources(Vendor::pugixml INTERFACE FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/include"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/include/pugixml.hpp"
          "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/include/pugiconfig.hpp")
add_library(PugiArchive STATIC wrapper.cpp)
target_include_directories(PugiArchive PUBLIC include)
target_link_libraries(PugiArchive PRIVATE Vendor::pugixml)
add_library(Standalone STATIC Standalone/standalone.cpp)
target_include_directories(Standalone PUBLIC Standalone/include)
