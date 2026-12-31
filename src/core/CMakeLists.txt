add_library(cmake2spm_core STATIC
    artifactbundle.cpp
    binary_links.cpp
    cmake.cpp
    compile_settings.cpp
    compiler_metadata.cpp
    configured_headers.cpp
    configured_input_plan.cpp
    configured_sources.cpp
    conversion.cpp
    conversion_staging.cpp
    discovery.cpp
    fetchcontent.cpp
    fetch_resolution.cpp
    fetched_public_headers.cpp
    forwarded_source_graph.cpp
    header_dependency_closure.cpp
    header_output.cpp
    header_utility.cpp
    imported_archive_trace.cpp
    inferred_archive.cpp
    installed_configured_layout.cpp
    installed_directory_layout.cpp
    installed_header_graph.cpp
    installed_headers.cpp
    installed_namespaced_layout.cpp
    installed_source_layout.cpp
    installed_source_list.cpp
    installed_split_layout.cpp
    installed_split_metadata.cpp
    installed_split_trace.cpp
    installed_threads_probe.cpp
    installed_trace_layout.cpp
    files.cpp
    localized_exclusions.cpp
    manifest.cpp
    narrow_layout.cpp
    native_zlib.cpp
    native_linux_libraries.cpp
    package_map.cpp
    public_header_fileset.cpp
    public_headers.cpp
    resource_compatibility.cpp
    resources.cpp
    target_compilation.cpp
    target_exclusions.cpp
    target_graph.cpp
    target_selection.cpp
    xcframework.cpp
)
target_include_directories(cmake2spm_core PRIVATE include)
set_target_properties(cmake2spm_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_libraries(cmake2spm_core PRIVATE nlohmann_json::nlohmann_json)
