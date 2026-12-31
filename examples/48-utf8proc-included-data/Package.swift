// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "utf8proc",
    products: [.library(name: "utf8proc", targets: ["utf8proc"])],
    targets: [
        .target(
            name: "utf8proc",
            path: ".",
            sources: ["utf8proc.c"],
            publicHeadersPath: "SwiftPMHeaders/utf8proc",
            cSettings: [.headerSearchPath("."), .define("UTF8PROC_EXPORTS"), .define("UTF8PROC_STATIC")],
            linkerSettings: []
        )
    ]
)
