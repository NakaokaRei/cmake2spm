set(PRIVATE_VALUE 2)
configure_file(private_config.h.in "${PROJECT_BINARY_DIR}/private_config.h" @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sources.cmake"
    "set(SOURCES api.c)\nset(PRIVATE_HEADERS private_helper.h)\n")
include("${CMAKE_CURRENT_BINARY_DIR}/sources.cmake")
add_library(SplitDirectoryHeaders STATIC ${SOURCES})
set_target_properties(SplitDirectoryHeaders PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(SplitDirectoryHeaders PUBLIC "$<BUILD_INTERFACE:${PROJECT_BINARY_DIR}>" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>" "$<INSTALL_INTERFACE:include>" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
INSTALL(TARGETS SplitDirectoryHeaders EXPORT SplitDirectoryTargets ARCHIVE DESTINATION lib)
