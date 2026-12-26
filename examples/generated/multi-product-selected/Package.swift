// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiProductSDK",
    products: [.library(name: "RootA", targets: ["RootA"]), .library(name: "RootB", targets: ["RootB"]), .library(name: "Shared", targets: ["Shared"])],
    targets: [
        .target(
            name: "Hidden",
            path: "hidden",
            sources: ["src/Hidden.c"],
            publicHeadersPath: "SwiftPMHeaders/Hidden",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Hidden")],
            linkerSettings: []
        ),
        .target(
            name: "RootA",
            dependencies: ["Shared"],
            path: "roota",
            sources: ["src/RootA.c"],
            publicHeadersPath: "SwiftPMHeaders/RootA",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "RootB",
            dependencies: ["Shared"],
            path: "rootb",
            sources: ["src/RootB.c"],
            publicHeadersPath: "SwiftPMHeaders/RootB",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Shared",
            dependencies: ["Hidden"],
            path: "shared",
            sources: ["src/Shared.c"],
            publicHeadersPath: "SwiftPMHeaders/Shared",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Hidden")],
            linkerSettings: []
        )
    ]
)
