// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "RawZlibSDK",
    products: [.library(name: "RawZlibSDK", targets: ["RawZlibSDK"])],
    targets: [
        .target(
            name: "RawZlibSDK",
            path: ".",
            sources: ["compression.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: [.linkedLibrary("z", .when(platforms: [.linux]))]
        )
    ]
)
