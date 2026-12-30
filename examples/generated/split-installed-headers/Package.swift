// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SplitHeaders",
    products: [.library(name: "SplitHeaders", targets: ["SplitHeaders"])],
    targets: [
        .target(
            name: "SplitHeaders",
            path: ".",
            sources: ["api.c"],
            publicHeadersPath: "SwiftPMHeaders/SplitHeaders",
            cSettings: [.headerSearchPath(".")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c99
)
