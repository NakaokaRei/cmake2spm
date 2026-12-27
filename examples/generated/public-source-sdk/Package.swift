// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PublicSourceSDK",
    products: [.library(name: "SDK", targets: ["SDK"]), .library(name: "Transform", targets: ["Transform"]), .library(name: "Value", targets: ["Value"])],
    targets: [
        .target(
            name: "SDK",
            dependencies: ["Transform"],
            path: "sdk",
            sources: ["src/SDK.c"],
            publicHeadersPath: "SwiftPMHeaders/SDK",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Transform",
            dependencies: ["Value"],
            path: "transform",
            sources: ["src/Transform.c"],
            publicHeadersPath: "SwiftPMHeaders/Transform",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Value",
            path: "value",
            sources: ["src/Value.c"],
            publicHeadersPath: "SwiftPMHeaders/Value",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
