// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SDK",
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .target(
            name: "HashFacade",
            dependencies: ["xxhash"],
            path: ".",
            sources: ["hash/hash.c"],
            publicHeadersPath: "SwiftPMHeaders/HashFacade",
            cSettings: [.headerSearchPath("hash/include"), .headerSearchPath("xxhash")],
            linkerSettings: []
        ),
        .target(
            name: "JsonFacade",
            dependencies: ["JsonParser"],
            path: ".",
            sources: ["json/json.c"],
            publicHeadersPath: "SwiftPMHeaders/JsonFacade",
            cSettings: [.headerSearchPath("json/include"), .headerSearchPath("parser/include")],
            linkerSettings: []
        ),
        .target(
            name: "JsonParser",
            dependencies: ["cjson", "xxhash"],
            path: ".",
            sources: ["parser/parser.c"],
            publicHeadersPath: "SwiftPMHeaders/JsonParser",
            cSettings: [.headerSearchPath("parser/include"), .headerSearchPath("cjson"), .headerSearchPath("xxhash")],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["HashFacade", "JsonFacade"],
            path: ".",
            sources: ["src/sdk.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("hash/include"), .headerSearchPath("json/include")],
            linkerSettings: []
        ),
        .target(
            name: "cjson",
            path: ".",
            sources: ["cjson/cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.headerSearchPath("cjson"), .define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        ),
        .target(
            name: "xxhash",
            path: ".",
            sources: ["xxhash/xxhash.c"],
            publicHeadersPath: "SwiftPMHeaders/xxhash",
            cSettings: [.headerSearchPath("xxhash")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c11
)
