// swift-tools-version: 6.2
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "FindArchiveSDK",
    products: [.library(name: "FindArchiveSDK", targets: ["FindArchiveSDK"])],
    targets: [
        .target(
            name: "FindArchiveSDK",
            dependencies: ["number"],
            path: ".",
            sources: ["wrapper.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "number", path: "SwiftPMBinaryArtifacts/number.artifactbundle")
    ]
)
