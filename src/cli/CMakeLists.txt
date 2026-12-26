add_executable(cmake2spm main.cpp)
target_include_directories(cmake2spm PRIVATE "${PROJECT_SOURCE_DIR}/src/core/include")
set_target_properties(cmake2spm PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_libraries(cmake2spm PRIVATE cmake2spm_core)
install(TARGETS cmake2spm RUNTIME DESTINATION bin)
