// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PublicConfiguredCpp",
    products: [.library(name: "Leaf", targets: ["Leaf"]), .library(name: "Middle", targets: ["Middle"]), .library(name: "Root", targets: ["Root"])],
    targets: [
        .target(
            name: "Leaf",
            path: "leaf",
            sources: ["leaf.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Leaf",
            cxxSettings: [.headerSearchPath("private")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Leaf"],
            path: "middle",
            sources: ["middle.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Middle",
            cxxSettings: [.headerSearchPath("private")],
            linkerSettings: []
        ),
        .target(
            name: "Root",
            dependencies: ["Middle"],
            path: "root",
            sources: ["root.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Root",
            cxxSettings: [.headerSearchPath("private")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx20
)
