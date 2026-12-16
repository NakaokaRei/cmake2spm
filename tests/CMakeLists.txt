add_executable(cmake2spm_manifest_tests
    unit/manifest_test.cpp
    ../src/manifest.cpp
    ../src/files.cpp
)
set_target_properties(cmake2spm_manifest_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_manifest_tests PRIVATE ../src/include)
target_link_libraries(cmake2spm_manifest_tests PRIVATE nlohmann_json::nlohmann_json)

foreach(case IN ITEMS static_library executable binary_resources invalid_string)
    add_test(NAME manifest.${case} COMMAND cmake2spm_manifest_tests ${case})
endforeach()
