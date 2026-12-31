// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiPugi",
    products: [.library(name: "Alpha", targets: ["Alpha"]), .library(name: "Beta", targets: ["Beta"])],
    targets: [
        .target(
            name: "Alpha",
            dependencies: ["pugixml_static"],
            path: ".",
            sources: ["src/Alpha.cpp"],
            publicHeadersPath: "include/Alpha",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: []
        ),
        .target(
            name: "Beta",
            dependencies: ["pugixml_static"],
            path: ".",
            sources: ["src/Beta.cpp"],
            publicHeadersPath: "include/Beta",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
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
