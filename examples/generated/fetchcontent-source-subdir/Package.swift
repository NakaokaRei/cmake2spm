// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "HashSDK",
    products: [.library(name: "HashSDK", targets: ["HashSDK"])],
    targets: [
        .target(
            name: "HashSDK",
            dependencies: ["xxhash"],
            path: ".",
            sources: ["src/HashSDK.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/hash_vendor")],
            linkerSettings: []
        ),
        .target(
            name: "xxhash",
            path: ".",
            sources: ["SwiftPMFetchContent/hash_vendor/xxhash.c"],
            publicHeadersPath: "SwiftPMHeaders/xxhash",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/hash_vendor")],
            linkerSettings: []
        )
    ]
)
