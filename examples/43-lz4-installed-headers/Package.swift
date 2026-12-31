// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "LZ4",
    products: [.library(name: "lz4_static", targets: ["lz4_static"])],
    targets: [
        .target(
            name: "lz4_static",
            path: ".",
            sources: ["lib/lz4.c", "lib/lz4file.c", "lib/lz4frame.c", "lib/lz4hc.c", "lib/xxhash.c"],
            publicHeadersPath: "SwiftPMHeaders/lz4_static",
            cSettings: [.headerSearchPath("lib"), .define("XXH_NAMESPACE", to: "LZ4_")],
            linkerSettings: []
        )
    ]
)
