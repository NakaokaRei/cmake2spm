// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ModularCPP",
    products: [.library(name: "ModularCPP", targets: ["ModularCPP"])],
    targets: [
        .target(
            name: "ModularCPP",
            dependencies: ["math_engine"],
            path: ".",
            sources: ["src/facade.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "math_engine",
            path: ".",
            sources: ["src/engine.cpp"],
            publicHeadersPath: "SwiftPMHeaders/math_engine",
            cxxSettings: [],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
