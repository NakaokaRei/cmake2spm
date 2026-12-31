// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "jansson",
    products: [.library(name: "jansson", targets: ["jansson"])],
    targets: [
        .target(
            name: "jansson",
            path: ".",
            sources: ["src/dtoa.c", "src/dump.c", "src/error.c", "src/hashtable.c", "src/hashtable_seed.c", "src/load.c", "src/memory.c", "src/pack_unpack.c", "src/strbuffer.c", "src/strconv.c", "src/utf.c", "src/value.c", "src/version.c"],
            publicHeadersPath: "SwiftPMHeaders/jansson",
            cSettings: [.headerSearchPath("include"), .headerSearchPath("private_include"), .define("HAVE_CONFIG_H"), .define("JANSSON_USING_CMAKE")],
            linkerSettings: []
        )
    ]
)
