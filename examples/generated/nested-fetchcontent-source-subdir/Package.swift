// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "NestedSDK",
    products: [.library(name: "NestedSDK", targets: ["NestedSDK"])],
    targets: [
        .target(
            name: "NestedSDK",
            dependencies: ["TinyValue"],
            path: ".",
            sources: ["src/NestedSDK.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("vendor/tiny/include")],
            linkerSettings: []
        ),
        .target(
            name: "TinyValue",
            path: ".",
            sources: ["vendor/tiny/src/TinyValue.c"],
            publicHeadersPath: "SwiftPMHeaders/TinyValue",
            cSettings: [.headerSearchPath("vendor/tiny/include")],
            linkerSettings: []
        )
    ]
)
