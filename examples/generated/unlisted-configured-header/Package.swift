// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "TraceSDK",
    products: [.library(name: "TraceSDK", targets: ["TraceSDK"])],
    targets: [
        .target(
            name: "TraceSDK",
            path: ".",
            sources: ["fixture.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("generated")],
            linkerSettings: []
        )
    ]
)
