// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "json-c",
    products: [.library(name: "json_c", targets: ["json_c"])],
    targets: [
        .target(
            name: "json_c",
            path: ".",
            sources: ["arraylist.c", "debug.c", "json_c_version.c", "json_object.c", "json_object_iterator.c", "json_patch.c", "json_pointer.c", "json_tokener.c", "json_util.c", "json_visit.c", "linkhash.c", "printbuf.c", "random_seed.c", "strerror_override.c"],
            publicHeadersPath: "SwiftPMHeaders/json_c",
            cSettings: [.headerSearchPath("."), .define("_GNU_SOURCE"), .define("_REENTRANT")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ]
)
