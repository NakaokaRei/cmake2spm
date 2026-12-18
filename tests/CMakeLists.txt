add_executable(cmake2spm_manifest_tests
    unit/manifest_test.cpp
    ../src/manifest.cpp
    ../src/files.cpp
)
set_target_properties(cmake2spm_manifest_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_manifest_tests PRIVATE ../src/include)
target_link_libraries(cmake2spm_manifest_tests PRIVATE nlohmann_json::nlohmann_json)

foreach(case IN ITEMS static_library executable multiple_products binary_resources ios_deployment invalid_string)
    add_test(NAME manifest.${case} COMMAND cmake2spm_manifest_tests ${case})
endforeach()

add_executable(cmake2spm_package_map_tests
    unit/package_map_test.cpp
    ../src/package_map.cpp
    ../src/cmake.cpp
    ../src/files.cpp
)
set_target_properties(cmake2spm_package_map_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_package_map_tests PRIVATE ../src/include)
target_link_libraries(cmake2spm_package_map_tests PRIVATE nlohmann_json::nlohmann_json)

foreach(case IN ITEMS git_package local_binaries remote_metadata invalid_maps)
    add_test(NAME package_map.${case} COMMAND cmake2spm_package_map_tests ${case})
endforeach()
add_test(NAME cmake.macos_toolchain_flags COMMAND cmake2spm_package_map_tests macos_toolchain_flags)
add_test(NAME cmake.ios_compile_flags COMMAND cmake2spm_package_map_tests ios_compile_flags)
add_test(NAME packaging.ios_package_snapshots COMMAND cmake2spm_package_map_tests ios_package_snapshots)

add_executable(cmake2spm_apple_slice_probe unit/apple_slice_probe.cpp ../src/package_map.cpp ../src/cmake.cpp ../src/files.cpp)
set_target_properties(cmake2spm_apple_slice_probe PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_apple_slice_probe PRIVATE ../src/include)
target_link_libraries(cmake2spm_apple_slice_probe PRIVATE nlohmann_json::nlohmann_json)

add_executable(cmake2spm_compile_settings_tests
    unit/compile_settings_test.cpp
    ../src/compile_settings.cpp
    ../src/manifest.cpp
    ../src/files.cpp
)
set_target_properties(cmake2spm_compile_settings_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_compile_settings_tests PRIVATE ../src/include)
target_link_libraries(cmake2spm_compile_settings_tests PRIVATE nlohmann_json::nlohmann_json)

foreach(case IN ITEMS dialects rejected_dialects flag_filtering definitions rejected_definitions)
    add_test(NAME compile_settings.${case} COMMAND cmake2spm_compile_settings_tests ${case})
endforeach()
