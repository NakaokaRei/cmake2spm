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
            sources: ["src/main.cpp"],
            cxxSettings: [.headerSearchPath("src/include")],
            linkerSettings: []
        ),
        .target(
            name: "cmake2spm_core",
            path: ".",
            sources: ["src/artifactbundle.cpp", "src/cmake.cpp", "src/compile_settings.cpp", "src/conversion.cpp", "src/discovery.cpp", "src/fetchcontent.cpp", "src/files.cpp", "src/inferred_archive.cpp", "src/manifest.cpp", "src/package_map.cpp", "src/resources.cpp", "src/xcframework.cpp"],
            publicHeadersPath: "SwiftPMHeaders/cmake2spm_core",
            cxxSettings: [.headerSearchPath("src/include"), .headerSearchPath("SwiftPMFetchContent/nlohmann_json/single_include")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
