// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PugiArchive",
    platforms: [.macOS("11.0")],
    products: [.library(name: "PugiArchive", targets: ["PugiArchive"])],
    targets: [
        .target(
            name: "PugiArchive",
            dependencies: ["XXHash", "pugixml"],
            path: ".",
            sources: ["wrapper_mixed.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "XXHash", path: "Vendor/XXHash.xcframework"),
        .binaryTarget(name: "pugixml", path: "SwiftPMBinaryArtifacts/pugixml.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
