// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ConfiguredSDK",
    products: [.library(name: "ConfiguredSDK", targets: ["ConfiguredSDK"])],
    targets: [
        .target(
            name: "ConfiguredSDK",
            path: ".",
            sources: ["fixture.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("private")],
            linkerSettings: []
        )
    ]
)
