// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ogg",
    products: [.library(name: "ogg", targets: ["ogg"])],
    targets: [
        .target(
            name: "ogg",
            path: ".",
            sources: ["src/bitwise.c", "src/framing.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
