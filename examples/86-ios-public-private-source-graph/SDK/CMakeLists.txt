cmake_minimum_required(VERSION 4.5)
project(PugiMixedSDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

add_library(Pugi::Binary STATIC IMPORTED)
set_target_properties(Pugi::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Pugi::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_HEADERS}")

add_library(Lower STATIC lower/lower.cpp)
target_include_directories(Lower PUBLIC lower/include)
target_link_libraries(Lower PUBLIC Pugi::Binary)

add_library(Side::Binary STATIC IMPORTED)
set_target_properties(Side::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${SIDE_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Side::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${SIDE_HEADERS}")

add_library(Offset STATIC offset/offset.cpp)
target_include_directories(Offset PUBLIC offset/include)
option(PUGI_CONFIGURED_OFFSET "Configure a private header for the forwarded source leaf" OFF)
if(PUGI_CONFIGURED_OFFSET)
    set(OFFSET_VALUE 2 CACHE STRING "Configured offset")
    configure_file(offset/offset_value.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/offset_value.h" @ONLY)
    option(PUGI_OFFSET_UTILITY "Model a declared private header utility" OFF)
    if(PUGI_OFFSET_UTILITY)
        # configure_file above produces the header. Conversion must not execute this command.
        add_custom_target(offset-definitions COMMAND ${CMAKE_COMMAND} -E false)
        add_dependencies(Offset offset-definitions)
    else()
        target_sources(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/offset_value.h")
    endif()
    target_include_directories(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
endif()
add_library(PrivateLeaf INTERFACE)
target_link_libraries(PrivateLeaf INTERFACE Side::Binary Offset)
add_library(PrivateDependencies INTERFACE)
target_link_libraries(PrivateDependencies INTERFACE PrivateLeaf)

add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PUBLIC Lower PRIVATE PrivateDependencies)


option(PUGI_RESOURCES "Configure runtime data for the resource variant" OFF)
if(PUGI_RESOURCES)
    set(MODEL_VERSION 42 CACHE STRING "Model data version")
    configure_file(settings.txt.in "${CMAKE_CURRENT_BINARY_DIR}/configured/settings.txt" @ONLY)
endif()
