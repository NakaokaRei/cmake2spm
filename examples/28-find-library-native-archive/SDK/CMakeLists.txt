cmake_minimum_required(VERSION 4.5)
project(FindArchiveSDK LANGUAGES C)
find_library(NUMBER_ARCHIVE NAMES number
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/lib" NO_DEFAULT_PATH REQUIRED)
option(EXAMPLE_UNKNOWN_IMPORT "Use an UNKNOWN IMPORTED library as many Find modules do" OFF)
if(EXAMPLE_UNKNOWN_IMPORT)
    add_library(Vendor::number UNKNOWN IMPORTED)
else()
    add_library(Vendor::number STATIC IMPORTED)
endif()
option(EXAMPLE_CONFIGURED_IMPORT "Declare identical Debug and Release archive locations" OFF)
if(EXAMPLE_UNKNOWN_IMPORT AND EXAMPLE_CONFIGURED_IMPORT)
    set_target_properties(Vendor::number PROPERTIES
        IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
        IMPORTED_LOCATION_DEBUG "${NUMBER_ARCHIVE}"
        IMPORTED_LOCATION_RELEASE "${NUMBER_ARCHIVE}"
        SYSTEM FALSE)
else()
    set_target_properties(Vendor::number PROPERTIES IMPORTED_LOCATION "${NUMBER_ARCHIVE}" SYSTEM FALSE)
endif()
target_include_directories(Vendor::number INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/include")
add_library(FindArchiveSDK STATIC wrapper.c)
target_include_directories(FindArchiveSDK PUBLIC include)
target_link_libraries(FindArchiveSDK PRIVATE Vendor::number)
