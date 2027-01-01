cmake_minimum_required(VERSION 4.5)
project(PugiForwardingSDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

add_library(Pugi::Binary STATIC IMPORTED)
set_target_properties(Pugi::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Pugi::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_HEADERS}")

add_library(Offset STATIC offset/offset.cpp)
target_include_directories(Offset PUBLIC offset/include)
add_library(PrivateDependencies INTERFACE)
target_link_libraries(PrivateDependencies INTERFACE Pugi::Binary Offset)
add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE PrivateDependencies)
