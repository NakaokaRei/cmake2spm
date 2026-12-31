// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "GeneratedSDK",
    products: [.library(name: "GeneratedSDK", targets: ["GeneratedSDK"])],
    targets: [
        .target(
            name: "GeneratedSDK",
            path: ".",
            sources: ["fixture.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("generated")],
            linkerSettings: []
        )
    ]
)
