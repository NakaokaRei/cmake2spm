// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "cJSON",
    products: [.library(name: "cjson", targets: ["cjson"]), .library(name: "cjson_utils", targets: ["cjson_utils"])],
    targets: [
        .target(
            name: "cjson",
            path: ".",
            sources: ["cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        ),
        .target(
            name: "cjson_utils",
            dependencies: ["cjson"],
            path: ".",
            sources: ["cJSON_Utils.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson_utils",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: []
        )
    ]
)
