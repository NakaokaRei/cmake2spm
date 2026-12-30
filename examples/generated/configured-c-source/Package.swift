// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ConfiguredSourceSDK",
    products: [.library(name: "ConfiguredSourceSDK", targets: ["ConfiguredSourceSDK"])],
    targets: [
        .target(
            name: "ConfiguredSourceSDK",
            path: ".",
            sources: ["generated/sdk.c"],
            publicHeadersPath: "SwiftPMHeaders/ConfiguredSourceSDK",
            cSettings: [.headerSearchPath("generated")],
            linkerSettings: []
        )
    ]
)
