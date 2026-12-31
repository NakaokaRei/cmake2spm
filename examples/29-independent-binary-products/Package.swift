// swift-tools-version: 6.2
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "BinaryProducts",
    products: [.library(name: "One", targets: ["One"]), .library(name: "Standalone", targets: ["Standalone"]), .library(name: "Two", targets: ["Two"])],
    targets: [
        .target(
            name: "One",
            dependencies: ["number"],
            path: ".",
            sources: ["One/one.c"],
            publicHeadersPath: "One/include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Standalone",
            path: ".",
            sources: ["Standalone/standalone.c"],
            publicHeadersPath: "Standalone/include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Two",
            dependencies: ["number", "bonus"],
            path: ".",
            sources: ["Two/two.c"],
            publicHeadersPath: "Two/include",
            cSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "bonus", path: "SwiftPMBinaryArtifacts/bonus.artifactbundle"),
        .binaryTarget(name: "number", path: "SwiftPMBinaryArtifacts/number.artifactbundle")
    ]
)
