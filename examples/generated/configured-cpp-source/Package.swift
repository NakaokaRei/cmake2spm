// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ConfiguredCpp",
    products: [.library(name: "ConfiguredCpp", targets: ["ConfiguredCpp"])],
    targets: [
        .target(
            name: "ConfiguredCpp",
            path: ".",
            sources: ["generated/value.cpp"],
            publicHeadersPath: "SwiftPMHeaders/ConfiguredCpp",
            cxxSettings: [.headerSearchPath("generated")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx20
)
