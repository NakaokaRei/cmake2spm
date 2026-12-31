// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PublicConfigured",
    products: [.library(name: "Leaf", targets: ["Leaf"]), .library(name: "Middle", targets: ["Middle"]), .library(name: "Root", targets: ["Root"]), .library(name: "Side", targets: ["Side"])],
    targets: [
        .target(
            name: "Leaf",
            path: "leaf",
            sources: ["leaf.c"],
            publicHeadersPath: "SwiftPMHeaders/Leaf",
            cSettings: [.headerSearchPath("private")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Leaf"],
            path: "middle",
            sources: ["middle.c"],
            publicHeadersPath: "SwiftPMHeaders/Middle",
            cSettings: [.headerSearchPath("private")],
            linkerSettings: []
        ),
        .target(
            name: "Root",
            dependencies: ["Middle", "Side"],
            path: "root",
            sources: ["root.c"],
            publicHeadersPath: "SwiftPMHeaders/Root",
            cSettings: [.headerSearchPath("private")],
            linkerSettings: []
        ),
        .target(
            name: "Side",
            dependencies: ["Leaf"],
            path: "side",
            sources: ["side.c"],
            publicHeadersPath: "SwiftPMHeaders/Side",
            cSettings: [.headerSearchPath("private")],
            linkerSettings: []
        )
    ]
)
