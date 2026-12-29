// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Root",
    products: [.library(name: "Leaf", targets: ["Leaf"]), .library(name: "Middle", targets: ["Middle"]), .library(name: "Root", targets: ["Root"])],
    targets: [
        .target(
            name: "Leaf",
            path: ".",
            sources: ["leaf/leaf.c"],
            publicHeadersPath: "leaf/include",
            cSettings: [.headerSearchPath("leaf/private")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Leaf"],
            path: ".",
            sources: ["middle/middle.c"],
            publicHeadersPath: "middle/include",
            cSettings: [.headerSearchPath("middle/private"), .headerSearchPath("leaf/include")],
            linkerSettings: []
        ),
        .target(
            name: "Root",
            dependencies: ["Middle"],
            path: ".",
            sources: ["root/root.c"],
            publicHeadersPath: "root/include",
            cSettings: [.headerSearchPath("middle/include")],
            linkerSettings: []
        )
    ]
)
