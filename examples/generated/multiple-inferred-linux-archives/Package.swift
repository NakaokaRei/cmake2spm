// swift-tools-version: 6.2
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ArchiveSDK",
    products: [.library(name: "ArchiveSDK", targets: ["ArchiveSDK"])],
    targets: [
        .target(
            name: "ArchiveSDK",
            dependencies: ["Second", "First"],
            path: ".",
            sources: ["wrapper.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "First", path: "SwiftPMBinaryArtifacts/First.artifactbundle"),
        .binaryTarget(name: "Second", path: "SwiftPMBinaryArtifacts/Second.artifactbundle")
    ]
)
