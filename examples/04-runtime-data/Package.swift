// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "RuntimeData",
    products: [.library(name: "RuntimeData", targets: ["RuntimeData"]), .library(name: "RuntimeDataResources", targets: ["RuntimeDataResources"])],
    targets: [
        .target(
            name: "RuntimeData",
            path: ".",
            exclude: ["SwiftPMResources", "data/presets/default.txt"],
            sources: ["src/preset.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(name: "RuntimeDataResources", path: "SwiftPMResources", resources: [.copy("Data")])
    ]
)
