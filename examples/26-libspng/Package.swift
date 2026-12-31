// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "libspng",
    products: [.library(name: "spng_static", targets: ["spng_static"])],
    targets: [
        .target(
            name: "spng_static",
            path: ".",
            sources: ["spng/spng.c"],
            publicHeadersPath: "spng",
            cSettings: [.define("SPNG_STATIC")],
            linkerSettings: [.linkedLibrary("z"), .linkedLibrary("m")]
        )
    ],
    cLanguageStandard: .gnu99
)
