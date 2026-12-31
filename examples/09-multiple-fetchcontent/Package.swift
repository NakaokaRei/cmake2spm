// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiJSON",
    products: [.library(name: "Alpha", targets: ["Alpha"]), .library(name: "Beta", targets: ["Beta"])],
    targets: [
        .target(
            name: "Alpha",
            dependencies: ["cjson"],
            path: ".",
            sources: ["alpha/src/Alpha.c"],
            publicHeadersPath: "alpha/include",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/json_vendor")],
            linkerSettings: []
        ),
        .target(
            name: "Beta",
            dependencies: ["cjson"],
            path: ".",
            sources: ["beta/src/Beta.c"],
            publicHeadersPath: "beta/include",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/json_vendor")],
            linkerSettings: []
        ),
        .target(
            name: "cjson",
            path: ".",
            sources: ["SwiftPMFetchContent/json_vendor/cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ]
)
