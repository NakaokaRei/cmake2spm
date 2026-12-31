// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "miniz",
    products: [.library(name: "miniz", targets: ["miniz"])],
    targets: [
        .target(
            name: "miniz",
            path: ".",
            sources: ["amalgamation/miniz.c"],
            publicHeadersPath: "SwiftPMHeaders/miniz",
            cSettings: [.headerSearchPath("amalgamation"), .define("_GNU_SOURCE")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .gnu90
)
