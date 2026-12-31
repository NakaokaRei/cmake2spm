// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SplitDirectoryHeaders",
    products: [.library(name: "SplitDirectoryHeaders", targets: ["SplitDirectoryHeaders"])],
    targets: [
        .target(
            name: "SplitDirectoryHeaders",
            path: ".",
            sources: ["src/lib/api.c"],
            publicHeadersPath: "SwiftPMHeaders/SplitDirectoryHeaders",
            cSettings: [.headerSearchPath("."), .headerSearchPath("include"), .headerSearchPath("src/lib")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c99
)
