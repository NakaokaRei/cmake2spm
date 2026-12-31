// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ZlibSDK",
    products: [.library(name: "ZlibSDK", targets: ["ZlibSDK"])],
    targets: [
        .target(
            name: "ZlibSDK",
            path: ".",
            sources: ["compression.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: [.linkedLibrary("z")]
        )
    ]
)
