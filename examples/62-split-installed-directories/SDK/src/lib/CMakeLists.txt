set(PRIVATE_VALUE 2)
configure_file(private_config.h.in "${PROJECT_BINARY_DIR}/private_config.h" @ONLY)
add_library(SplitDirectoryHeaders STATIC api.c)
set_target_properties(SplitDirectoryHeaders PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(SplitDirectoryHeaders PUBLIC "${PROJECT_BINARY_DIR}" "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
INSTALL(TARGETS SplitDirectoryHeaders ARCHIVE DESTINATION lib)
