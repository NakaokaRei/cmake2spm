// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "cmake2spm",
    platforms: [.macOS("10.15")],
    products: [.executable(name: "cmake2spm", targets: ["cmake2spm"])],
    targets: [
        .executableTarget(
            name: "cmake2spm",
            dependencies: ["cmake2spm_core"],
            path: ".",
            exclude: ["examples", "tests", "docs"],
            sources: ["src/cli/main.cpp"],
            cxxSettings: [.headerSearchPath("src/core/include")],
            linkerSettings: []
        ),
        .target(
            name: "cmake2spm_core",
            path: ".",
            exclude: ["examples", "tests", "docs"],
            sources: ["src/core/artifactbundle.cpp", "src/core/binary_links.cpp", "src/core/cmake.cpp", "src/core/compile_settings.cpp", "src/core/compiler_metadata.cpp", "src/core/configured_headers.cpp", "src/core/configured_input_plan.cpp", "src/core/configured_sources.cpp", "src/core/conversion.cpp", "src/core/conversion_staging.cpp", "src/core/discovery.cpp", "src/core/fetch_resolution.cpp", "src/core/fetchcontent.cpp", "src/core/fetched_public_headers.cpp", "src/core/files.cpp", "src/core/forwarded_source_graph.cpp", "src/core/header_dependency_closure.cpp", "src/core/header_output.cpp", "src/core/header_utility.cpp", "src/core/imported_archive_trace.cpp", "src/core/inferred_archive.cpp", "src/core/installed_configured_layout.cpp", "src/core/installed_directory_layout.cpp", "src/core/installed_header_graph.cpp", "src/core/installed_headers.cpp", "src/core/installed_namespaced_layout.cpp", "src/core/installed_source_layout.cpp", "src/core/installed_source_list.cpp", "src/core/installed_split_layout.cpp", "src/core/installed_split_metadata.cpp", "src/core/installed_split_trace.cpp", "src/core/installed_threads_probe.cpp", "src/core/installed_trace_layout.cpp", "src/core/localized_exclusions.cpp", "src/core/manifest.cpp", "src/core/narrow_layout.cpp", "src/core/native_linux_libraries.cpp", "src/core/native_zlib.cpp", "src/core/package_map.cpp", "src/core/public_header_fileset.cpp", "src/core/public_headers.cpp", "src/core/resource_compatibility.cpp", "src/core/resources.cpp", "src/core/target_compilation.cpp", "src/core/target_exclusions.cpp", "src/core/target_graph.cpp", "src/core/target_selection.cpp", "src/core/xcframework.cpp"],
            publicHeadersPath: "SwiftPMHeaders/cmake2spm_core",
            cxxSettings: [.headerSearchPath("src/core/include"), .headerSearchPath("SwiftPMFetchContent/nlohmann_json/single_include")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
