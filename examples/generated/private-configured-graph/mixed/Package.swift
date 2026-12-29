// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Root",
    products: [.library(name: "Root", targets: ["Root"])],
    targets: [
        .target(
            name: "Leaf",
            path: "leaf",
            sources: ["leaf.c"],
            publicHeadersPath: "SwiftPMHeaders/Leaf",
            cSettings: [.headerSearchPath("private"), .headerSearchPath("SwiftPMPrivateHeaders/Leaf")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Leaf"],
            path: "middle",
            sources: ["middle.c"],
            publicHeadersPath: "SwiftPMHeaders/Middle",
            cSettings: [.headerSearchPath("private"), .headerSearchPath("SwiftPMPrivateHeaders/Leaf")],
            linkerSettings: []
        ),
        .target(
            name: "Root",
            dependencies: ["Middle"],
            path: "root",
            sources: ["root.c"],
            publicHeadersPath: "SwiftPMHeaders/Root",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
