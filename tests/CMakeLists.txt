add_executable(cmake2spm_manifest_tests
    unit/manifest_test.cpp
)
set_target_properties(cmake2spm_manifest_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_manifest_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_manifest_tests PRIVATE cmake2spm_core)

foreach(case IN ITEMS static_library executable multiple_products binary_resources ios_deployment invalid_string)
    add_test(NAME manifest.${case} COMMAND cmake2spm_manifest_tests ${case})
endforeach()

add_executable(cmake2spm_package_map_tests
    unit/package_map_test.cpp
)
set_target_properties(cmake2spm_package_map_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_package_map_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_package_map_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)

foreach(case IN ITEMS git_package local_binaries remote_metadata invalid_maps)
    add_test(NAME package_map.${case} COMMAND cmake2spm_package_map_tests ${case})
endforeach()
add_test(NAME cmake.macos_toolchain_flags COMMAND cmake2spm_package_map_tests macos_toolchain_flags)
add_test(NAME cmake.ios_compile_flags COMMAND cmake2spm_package_map_tests ios_compile_flags)
add_test(NAME packaging.ios_package_snapshots COMMAND cmake2spm_package_map_tests ios_package_snapshots)
add_test(NAME packaging.ios_bundle_sets COMMAND cmake2spm_package_map_tests ios_bundle_sets)

add_executable(cmake2spm_apple_slice_probe unit/apple_slice_probe.cpp)
set_target_properties(cmake2spm_apple_slice_probe PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_apple_slice_probe PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_apple_slice_probe PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)

add_executable(cmake2spm_compile_settings_tests
    unit/compile_settings_test.cpp
)
set_target_properties(cmake2spm_compile_settings_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_compile_settings_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_compile_settings_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)

foreach(case IN ITEMS dialects rejected_dialects flag_filtering preserved_flags definitions rejected_definitions library_source_filenames
                      implicit_gnu implicit_iso implicit_missing implicit_mismatch implicit_duplicate implicit_unsupported implicit_arg
                      native_threads_link native_linux_links native_raw_zlib_link native_math_found native_math_absent native_math_c_only native_math_custom native_math_static native_math_sysroot native_math_cross)
    add_test(NAME compile_settings.${case} COMMAND cmake2spm_compile_settings_tests ${case})
endforeach()

add_executable(cmake2spm_xcframework_discovery_tests unit/xcframework_discovery_test.cpp)
set_target_properties(cmake2spm_xcframework_discovery_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_xcframework_discovery_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_xcframework_discovery_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)

foreach(case IN ITEMS direct not_an_existing_bundle forwarded macos_forwarded_bare ios_flat_forwarded)
    add_test(NAME xcframework_discovery.${case} COMMAND cmake2spm_xcframework_discovery_tests ${case})
endforeach()

add_executable(cmake2spm_framework_alias_tests unit/framework_alias_test.cpp)
set_target_properties(cmake2spm_framework_alias_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_framework_alias_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_framework_alias_tests PRIVATE cmake2spm_core)
foreach(case IN ITEMS public_aliases invalid_version_or_alias unexpected_entries)
    add_test(NAME framework_alias.${case} COMMAND cmake2spm_framework_alias_tests ${case})
endforeach()

add_executable(cmake2spm_public_header_tests unit/public_headers_test.cpp)
set_target_properties(cmake2spm_public_header_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_public_header_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_public_header_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)

foreach(case IN ITEMS proven_local_headers unproven_link_site unproven_cpp_definition
         plan_private_leaf plan_shared_private_leaf plan_nested_private_graph plan_deep_private_graph reject_public_private_leaf
         reject_hidden_public_link reject_private_cycle reject_unreachable_private_graph
         shared_private_provenance wrong_shared_private_site
         nested_private_provenance reject_transitive_private_include
         multiple_public_roots reject_private_selected_product reject_missing_public_root reject_second_public_root_site
         plan_separate_private_products reject_private_product_public_incoming
         plan_private_nonleaf_products reject_private_product_public_outgoing reject_private_product_unproven_edge validate_separate_private_product
         infer_proven_public_graph infer_private_only infer_public_below_private_root infer_no_proven_public infer_imported_source_graph
         infer_shared_source_graph infer_duplicate_public_site infer_nonlocal_source_graph
         default_selected default_automatic default_single_selected default_cxx_native_math default_extra_include
         default_compile_definition default_reserved_directory default_unproven_edge
         default_hidden_public default_private_only default_extra_dependency default_generated_source
         default_duplicate_header default_public_only_c default_public_only_cpp default_private_only_cpp default_private_only_automatic
         default_private_only_unselected default_public_below_private_root default_no_links
         fetched_public_c_proven fetched_public_c_wrong_site fetched_public_c_private_edge
         fetched_public_c_transitive_public fetched_public_c_export_definition fetched_public_c_cpp
         fetched_public_c_inherited_definition fetched_public_c_compile_option
         fetched_public_c_duplicate_header fetched_public_c_extra_link
         fetched_graph_deep fetched_graph_diamond fetched_graph_wrong_site fetched_graph_wrong_order
         fetched_graph_extra_include fetched_graph_mixed_nonleaf fetched_graph_collision
         fetched_graph_private_edge fetched_graph_cycle fetched_graph_file_dir_collision fetched_graph_unselected
         fetched_graph_cpp17 fetched_graph_cpp20 fetched_graph_cpp_mixed fetched_graph_cpp_mismatch
         fetched_graph_cpp_gnu fetched_graph_cpp_extra_flag fetched_graph_cpp_implicit
         fetched_graph_private_fetched_proven fetched_graph_private_fetched_wrong_site
         fetched_graph_private_fetched_public fetched_graph_private_fetched_unproven_origin
         fetched_graph_private_fetched_collision fetched_graph_private_fetched_system
         fetched_graph_private_fetched_wrong_path fetched_graph_private_fetched_wrong_order)
    add_test(NAME public_headers.${case} COMMAND cmake2spm_public_header_tests ${case})
endforeach()

add_executable(cmake2spm_target_selection_tests unit/target_selection_test.cpp)
set_target_properties(cmake2spm_target_selection_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_target_selection_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_target_selection_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS single_target multi_target duplicate_ids)
    add_test(NAME target_selection.${case} COMMAND cmake2spm_target_selection_tests ${case})
endforeach()

add_executable(cmake2spm_narrow_layout_tests unit/narrow_layout_test.cpp)
set_target_properties(cmake2spm_narrow_layout_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_narrow_layout_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_narrow_layout_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS single_layout private_hidden_graph_proof facade_layout cpp_facade_layout cpp_math_facade_layout nested_facade_layout rejected_facade_layout)
    add_test(NAME narrow_layout.${case} COMMAND cmake2spm_narrow_layout_tests ${case})
endforeach()

add_executable(cmake2spm_header_output_tests unit/header_output_test.cpp)
set_target_properties(cmake2spm_header_output_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_header_output_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_header_output_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS narrow_output auxiliary_rollback existing_auxiliary plain_installed_output explicit_umbrella_layout incomplete_flat_umbrella_output public_header_prelude_output explicit_header_map_output)
    add_test(NAME header_output.${case} COMMAND cmake2spm_header_output_tests ${case})
endforeach()

add_executable(cmake2spm_binary_links_tests unit/binary_links_test.cpp)
set_target_properties(cmake2spm_binary_links_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_binary_links_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_binary_links_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS provenance duplicate_raw duplicate_named)
    add_test(NAME binary_links.${case} COMMAND cmake2spm_binary_links_tests ${case})
endforeach()

add_executable(cmake2spm_target_compilation_tests unit/target_compilation_test.cpp)
set_target_properties(cmake2spm_target_compilation_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_target_compilation_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_target_compilation_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS compile_group unsupported_flags missing_include fetched_system_include reject_fetched_system_include
         same_source_system_providers fetched_system_same_source_directory
         fetched_system_same_source_wrong_file fetched_system_same_source_wrong_command
         fetched_system_same_source_no_own_interface fetched_system_same_source_no_direct_peer)
    add_test(NAME target_compilation.${case} COMMAND cmake2spm_target_compilation_tests ${case})
endforeach()

add_executable(cmake2spm_fetch_resolution_tests unit/fetch_resolution_test.cpp)
set_target_properties(cmake2spm_fetch_resolution_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_fetch_resolution_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_fetch_resolution_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS matching build_dependency_order multiple_targets_one_source verified_git_source changed_graph changed_link_site changed_source_tree changed_fetched_tree
         reject_imported reject_generated reject_build_include reject_symlink reject_same_tree configured_discovery source_subdirectory nested_source_subdirectory)
    add_test(NAME fetch_resolution.${case} COMMAND cmake2spm_fetch_resolution_tests ${case})
endforeach()

add_executable(cmake2spm_native_zlib_tests unit/native_zlib_test.cpp)
set_target_properties(cmake2spm_native_zlib_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_native_zlib_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_native_zlib_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS direct public forwarded wrong_site duplicate compile_only object_dependency preserve_hook inert_probe_metadata
                      native_math extra_fragment duplicate_math reordered forwarded_math
                      unused_import linked_import interface_import different_import)
    add_test(NAME native_zlib.${case} COMMAND cmake2spm_native_zlib_tests ${case})
endforeach()

add_executable(cmake2spm_inferred_archive_tests unit/inferred_archive_test.cpp)
set_target_properties(cmake2spm_inferred_archive_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_inferred_archive_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_inferred_archive_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS three archive_collision module_collision header_shadow public_link generate_map ambiguous_map_name cxx_map generate_cxx_map cxx_map_mixed cxx_map_no_apple cxx_map_h_only symlink_map nested_map
                      include_directory directory_extra directory_symlink directory_sources directory_cxx directory_multiple
                      cxx_directory_map cxx_directory_extra cxx_directory_symlink cxx_directory_mixed cxx_directory_no_apple cxx_directory_h_only
                      unknown_proof unknown_configured_proof unknown_missing unknown_extra_line unknown_nonroot unknown_wrong_extension unknown_config_path unknown_mismatch unknown_unsupported unknown_duplicate_target unknown_incomplete_config unknown_implicit_mapping unknown_cache_mapping
                      multiple_owners conflicting_owner duplicate_owner cross_product_collision
                      mixed_headers mixed_module mixed_shadow mixed_symlink mixed_overlap
                      bare_apple_options bare_apple_defines bare_apple_targets bare_apple_mapping bare_apple_preview)
    add_test(NAME inferred_archive.${case} COMMAND cmake2spm_inferred_archive_tests ${case})
endforeach()

add_executable(cmake2spm_target_exclusions_tests unit/target_exclusions_test.cpp)
set_target_properties(cmake2spm_target_exclusions_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_target_exclusions_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_target_exclusions_tests PRIVATE cmake2spm_core)
foreach(case IN ITEMS explicit_exclusions invalid_exclusions protected_inputs inferred_localization)
    add_test(NAME target_exclusions.${case} COMMAND cmake2spm_target_exclusions_tests ${case})
endforeach()

add_executable(cmake2spm_generated_headers_tests unit/generated_headers_test.cpp)
set_target_properties(cmake2spm_generated_headers_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_generated_headers_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_generated_headers_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS configured_and_existing missing_and_unproven invalid_paths_and_duplicates inferred_configured_headers rejects_inferred_configured_headers root_configure_trace_headers bounded_configure_script_discovery default_root_trace_requires_single_owner default_independent_products configured_input_planning rejects_cross_product_configured_headers installed_header_layout_proof split_install_metadata_proof generated_source_list_proof unused_threads_probe_proof local_configure_module_proof namespaced_install_headers_proof subdirectory_configured_install_proof auxiliary_install_trace_proof private_root_install_trace_proof installed_header_graph_proof installed_directory_layout_proof traced_root_installed_header_proof configured_c_source_layout_proof configured_cpp_source_layout_proof default_public_configured_graph exact_private_configured_include_proof default_private_configured_graph)
    add_test(NAME generated_headers.${case} COMMAND cmake2spm_generated_headers_tests ${case})
endforeach()

add_executable(cmake2spm_header_utility_tests unit/header_utility_test.cpp)
set_target_properties(cmake2spm_header_utility_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_header_utility_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_header_utility_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS verified_utility rejected_utility rejects_source_mutation verified_inferred_headers rejected_inferred_headers)
    add_test(NAME header_utility.${case} COMMAND cmake2spm_header_utility_tests ${case})
endforeach()

add_executable(cmake2spm_resource_compatibility_tests unit/resource_compatibility_test.cpp)
set_target_properties(cmake2spm_resource_compatibility_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_resource_compatibility_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_resource_compatibility_tests PRIVATE cmake2spm_core)
foreach(case IN ITEMS mappings path_collisions target_collisions)
    add_test(NAME resource_compatibility.${case} COMMAND cmake2spm_resource_compatibility_tests ${case})
endforeach()

add_executable(cmake2spm_public_header_fileset_tests unit/public_header_fileset_test.cpp)
set_target_properties(cmake2spm_public_header_fileset_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_public_header_fileset_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_public_header_fileset_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS proven_members rejects_unproven multiple_sets overlapping_memberships)
    add_test(NAME public_header_fileset.${case} COMMAND cmake2spm_public_header_fileset_tests ${case})
endforeach()

add_executable(cmake2spm_header_dependency_closure_tests unit/header_dependency_closure_test.cpp)
set_target_properties(cmake2spm_header_dependency_closure_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_header_dependency_closure_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_header_dependency_closure_tests PRIVATE cmake2spm_core)
foreach(case IN ITEMS transitive_support rejects_unproven rejects_unbounded nested_entry_proof)
    add_test(NAME header_dependency_closure.${case} COMMAND cmake2spm_header_dependency_closure_tests ${case})
endforeach()

add_executable(cmake2spm_executable_link_tests unit/executable_link_test.cpp)
set_target_properties(cmake2spm_executable_link_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_executable_link_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_executable_link_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS valid_chain invalid_chain)
    add_test(NAME executable_link.${case} COMMAND cmake2spm_executable_link_tests ${case})
endforeach()

add_executable(cmake2spm_forwarded_source_graph_tests unit/forwarded_source_graph_test.cpp)
set_target_properties(cmake2spm_forwarded_source_graph_tests PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_forwarded_source_graph_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_forwarded_source_graph_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS deep rejects math interface_tree utility_leaf)
    add_test(NAME forwarded_source_graph.${case} COMMAND cmake2spm_forwarded_source_graph_tests ${case})
endforeach()

add_executable(cmake2spm_file_api_reader_tests unit/file_api_reader_test.cpp)
set_target_properties(cmake2spm_file_api_reader_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(cmake2spm_file_api_reader_tests PRIVATE ../src/core/include)
target_link_libraries(cmake2spm_file_api_reader_tests PRIVATE cmake2spm_core nlohmann_json::nlohmann_json)
foreach(case IN ITEMS valid symlinks filenames special_files malformed)
    add_test(NAME file_api_reader.${case} COMMAND cmake2spm_file_api_reader_tests ${case})
    set_tests_properties(file_api_reader.${case} PROPERTIES TIMEOUT 10)
endforeach()
