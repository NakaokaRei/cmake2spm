// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Top",
    platforms: [.macOS("13.0")],
    products: [.library(name: "Top", targets: ["Top"]), .library(name: "TopResources", targets: ["TopResources"])],
    targets: [
        .target(
            name: "Core",
            dependencies: ["Number"],
            path: ".",
            exclude: ["SwiftPMResources", "assets/presets/default.txt"],
            sources: ["core/core.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Core",
            cxxSettings: [.headerSearchPath("core/include"), .headerSearchPath("generated"), .define("SAMPLE_PREBUILT_HEADER")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Core"],
            path: ".",
            exclude: ["SwiftPMResources", "assets/presets/default.txt"],
            sources: ["middle/middle.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Middle",
            cxxSettings: [.headerSearchPath("middle/include"), .headerSearchPath("core/include")],
            linkerSettings: []
        ),
        .target(
            name: "Offset",
            path: ".",
            exclude: ["SwiftPMResources", "assets/presets/default.txt"],
            sources: ["offset/offset.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Offset",
            cxxSettings: [.headerSearchPath("offset/include"), .headerSearchPath("offset-generated"), .define("SAMPLE_FORWARDED_CONFIGURED_HEADER")],
            linkerSettings: []
        ),
        .target(
            name: "Top",
            dependencies: ["Middle", "Side", "Offset"],
            path: ".",
            exclude: ["SwiftPMResources", "assets/presets/default.txt"],
            sources: ["top/top.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Top",
            cxxSettings: [.headerSearchPath("middle/include"), .headerSearchPath("core/include"), .headerSearchPath("offset/include"), .define("SAMPLE_MIXED_PRIVATE")],
            linkerSettings: []
        ),
        .target(name: "TopResources", path: "SwiftPMResources", resources: [.copy("Data")]),
        .binaryTarget(name: "Number", path: "Vendor/Number.xcframework"),
        .binaryTarget(name: "Side", path: "Vendor/Side.xcframework")
    ],
    cxxLanguageStandard: .cxx20
)
