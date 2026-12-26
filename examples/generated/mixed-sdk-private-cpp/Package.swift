// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ExampleSDK",
    products: [.library(name: "ExampleSDK", targets: ["ExampleSDK"])],
    targets: [
        .target(
            name: "ExampleSDK",
            dependencies: ["sdk_core", "sdk_metrics"],
            path: ".",
            sources: ["sdk.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "cjson",
            path: ".",
            sources: ["SwiftPMFetchContent/cjson_source/cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        ),
        .target(
            name: "sdk_core",
            dependencies: ["sdk_json", "RemoteNumber"],
            path: ".",
            sources: ["core.cpp"],
            publicHeadersPath: "SwiftPMHeaders/sdk_core",
            cxxSettings: [.headerSearchPath("version"), .headerSearchPath("config/include"), .define("SDK_PRIVATE_OFFSET", to: "3")],
            linkerSettings: []
        ),
        .target(
            name: "sdk_json",
            dependencies: ["cjson"],
            path: ".",
            sources: ["json.c"],
            publicHeadersPath: "SwiftPMHeaders/sdk_json",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/cjson_source")],
            linkerSettings: []
        ),
        .target(
            name: "sdk_metrics",
            path: ".",
            sources: ["metrics.c"],
            publicHeadersPath: "SwiftPMHeaders/sdk_metrics",
            cSettings: [],
            linkerSettings: []
        ),
        .binaryTarget(name: "RemoteNumber", path: "Vendor/RemoteNumber.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
