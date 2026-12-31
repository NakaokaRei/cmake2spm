// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "cJSON",
    products: [.library(name: "cjson", targets: ["cjson"])],
    targets: [
        .target(
            name: "cjson",
            path: ".",
            sources: ["cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ]
)
