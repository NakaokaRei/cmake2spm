cmake_minimum_required(VERSION 4.5)
project(PugiConfiguredSDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

add_library(Pugi::Binary STATIC IMPORTED)
set_target_properties(Pugi::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Pugi::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_HEADERS}")

set(MODEL_VERSION 42 CACHE STRING "Configured version")
configure_file(lower/model_version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/model_version.h" @ONLY)
configure_file(settings.txt.in "${CMAKE_CURRENT_BINARY_DIR}/configured/settings.txt" @ONLY)

add_library(Lower STATIC lower/lower.cpp)
target_include_directories(Lower PUBLIC lower/include PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
option(PUGI_CONFIGURED_UTILITY "Model an explicitly mapped utility dependency" OFF)
if(PUGI_CONFIGURED_UTILITY)
    # The configure_file above produces the header; the converter must not run
    # this command. A real project may instead refresh its prepared header.
    add_custom_target(model-definitions COMMAND ${CMAKE_COMMAND} -E false)
    add_dependencies(Lower model-definitions)
else()
    target_sources(Lower PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/model_version.h")
endif()
target_link_libraries(Lower PUBLIC Pugi::Binary)

add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PUBLIC Lower)
