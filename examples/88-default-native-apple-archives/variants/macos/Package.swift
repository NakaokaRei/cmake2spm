// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "DefaultAppleArchives",
    platforms: [.macOS("11.0")],
    products: [.library(name: "PugiArchive", targets: ["PugiArchive"]), .library(name: "Standalone", targets: ["Standalone"])],
    targets: [
        .target(
            name: "PugiArchive",
            dependencies: ["pugixml"],
            path: ".",
            sources: ["wrapper.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Standalone",
            path: ".",
            sources: ["Standalone/standalone.cpp"],
            publicHeadersPath: "Standalone/include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "pugixml", path: "SwiftPMBinaryArtifacts/pugixml.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
