// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Top",
    platforms: [.macOS("13.0")],
    products: [.library(name: "Top", targets: ["Top"])],
    targets: [
        .target(
            name: "Core",
            dependencies: ["Number"],
            path: ".",
            sources: ["core/core.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Core",
            cxxSettings: [.headerSearchPath("core/include")],
            linkerSettings: []
        ),
        .target(
            name: "Middle",
            dependencies: ["Core"],
            path: ".",
            sources: ["middle/middle.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Middle",
            cxxSettings: [.headerSearchPath("middle/include"), .headerSearchPath("core/include")],
            linkerSettings: []
        ),
        .target(
            name: "Offset",
            path: ".",
            sources: ["offset/offset.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Offset",
            cxxSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .target(
            name: "Top",
            dependencies: ["Middle", "Side", "Offset"],
            path: ".",
            sources: ["top/top.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Top",
            cxxSettings: [.headerSearchPath("middle/include"), .headerSearchPath("core/include"), .headerSearchPath("offset/include"), .define("SAMPLE_MIXED_PRIVATE")],
            linkerSettings: []
        ),
        .binaryTarget(name: "Number", path: "Vendor/Number.xcframework"),
        .binaryTarget(name: "Side", path: "Vendor/Side.xcframework")
    ],
    cxxLanguageStandard: .cxx20
)
