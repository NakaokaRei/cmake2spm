// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PlainLibrary",
    products: [.library(name: "PlainLibrary", targets: ["PlainLibrary"])],
    targets: [
        .target(
            name: "PlainLibrary",
            path: ".",
            sources: ["plain.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
