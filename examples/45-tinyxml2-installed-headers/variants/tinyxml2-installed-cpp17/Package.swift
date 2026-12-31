// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "tinyxml2",
    products: [.library(name: "tinyxml2", targets: ["tinyxml2"])],
    targets: [
        .target(
            name: "tinyxml2",
            path: ".",
            sources: ["tinyxml2.cpp"],
            publicHeadersPath: "SwiftPMHeaders/tinyxml2",
            cxxSettings: [.headerSearchPath("."), .define("_FILE_OFFSET_BITS", to: "64")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
