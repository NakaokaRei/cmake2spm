// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ConfiguredProducts",
    products: [.library(name: "Left", targets: ["Left"]), .library(name: "Plain", targets: ["Plain"]), .library(name: "Right", targets: ["Right"])],
    targets: [
        .target(
            name: "Left",
            path: ".",
            sources: ["left/answer.c"],
            publicHeadersPath: "left/include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Plain",
            path: ".",
            sources: ["plain/answer.c"],
            publicHeadersPath: "plain/include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Right",
            path: ".",
            sources: ["right/answer.c"],
            publicHeadersPath: "right/include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
