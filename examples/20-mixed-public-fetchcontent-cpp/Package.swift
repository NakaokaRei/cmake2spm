// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PublicPugiSDK",
    products: [.library(name: "Alpha", targets: ["Alpha"]), .library(name: "Beta", targets: ["Beta"]), .library(name: "Delta", targets: ["Delta"]), .library(name: "Gamma", targets: ["Gamma"]), .library(name: "Omega", targets: ["Omega"])],
    targets: [
        .target(
            name: "Alpha",
            dependencies: ["pugixml_static"],
            path: ".",
            sources: ["alpha/src/Alpha.cpp"],
            publicHeadersPath: "alpha/include",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: []
        ),
        .target(
            name: "Beta",
            dependencies: ["Alpha", "pugixml_static"],
            path: ".",
            sources: ["beta/src/Beta.cpp"],
            publicHeadersPath: "beta/include",
            cxxSettings: [.headerSearchPath("alpha/include"), .headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: []
        ),
        .target(
            name: "Delta",
            dependencies: ["Alpha"],
            path: ".",
            sources: ["delta/src/Delta.cpp"],
            publicHeadersPath: "delta/include",
            cxxSettings: [.headerSearchPath("alpha/include")],
            linkerSettings: []
        ),
        .target(
            name: "Gamma",
            dependencies: ["Beta"],
            path: ".",
            sources: ["gamma/src/Gamma.cpp"],
            publicHeadersPath: "gamma/include",
            cxxSettings: [.headerSearchPath("beta/include"), .headerSearchPath("alpha/include")],
            linkerSettings: []
        ),
        .target(
            name: "Omega",
            dependencies: ["Gamma", "pugixml_static", "Delta"],
            path: ".",
            sources: ["omega/src/Omega.cpp"],
            publicHeadersPath: "omega/include",
            cxxSettings: [.headerSearchPath("gamma/include"), .headerSearchPath("beta/include"), .headerSearchPath("alpha/include"), .headerSearchPath("SwiftPMFetchContent/pugi_vendor/src"), .headerSearchPath("delta/include")],
            linkerSettings: []
        ),
        .target(
            name: "pugixml_static",
            path: ".",
            sources: ["SwiftPMFetchContent/pugi_vendor/src/pugixml.cpp"],
            publicHeadersPath: "SwiftPMHeaders/pugixml_static",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ],
    cxxLanguageStandard: .cxx20
)
