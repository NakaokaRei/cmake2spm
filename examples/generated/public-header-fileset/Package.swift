// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "FileSetSDK",
    products: [.library(name: "FileSetSDK", targets: ["FileSetSDK"])],
    targets: [
        .target(
            name: "FileSetSDK",
            path: ".",
            sources: ["src/FileSet/value.cpp"],
            publicHeadersPath: "SwiftPMHeaders/FileSetSDK",
            cxxSettings: [.headerSearchPath("src")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
