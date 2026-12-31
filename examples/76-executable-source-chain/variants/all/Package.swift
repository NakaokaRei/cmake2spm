// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ExecutableChain",
    products: [.executable(name: "ChainTool", targets: ["ChainTool"]), .library(name: "Four", targets: ["Four"]), .library(name: "One", targets: ["One"]), .library(name: "Three", targets: ["Three"]), .library(name: "Two", targets: ["Two"])],
    targets: [
        .executableTarget(
            name: "ChainTool",
            dependencies: ["One"],
            path: ".",
            sources: ["cli/main.c"],
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Four",
            path: ".",
            sources: ["four/four.c"],
            publicHeadersPath: "SwiftPMHeaders/Four",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "One",
            dependencies: ["Two"],
            path: ".",
            sources: ["one/one.c"],
            publicHeadersPath: "SwiftPMHeaders/One",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Three",
            dependencies: ["Four"],
            path: ".",
            sources: ["three/three.c"],
            publicHeadersPath: "SwiftPMHeaders/Three",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Two",
            dependencies: ["Three"],
            path: ".",
            sources: ["two/two.c"],
            publicHeadersPath: "SwiftPMHeaders/Two",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
