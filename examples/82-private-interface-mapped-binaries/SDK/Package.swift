// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SampleSDK",
    platforms: [.macOS("13.0")],
    products: [.library(name: "SampleSDK", targets: ["SampleSDK"])],
    targets: [
        .target(
            name: "Offset",
            path: ".",
            sources: ["offset/offset.c"],
            publicHeadersPath: "SwiftPMHeaders/Offset",
            cSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .target(
            name: "SampleSDK",
            dependencies: ["First", "Offset", "Second"],
            path: ".",
            sources: ["sdk.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .binaryTarget(name: "First", path: "Vendor/First.xcframework"),
        .binaryTarget(name: "Second", path: "Vendor/Second.xcframework")
    ]
)
