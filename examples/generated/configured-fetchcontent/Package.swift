// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "JSONXMLSDK",
    products: [.library(name: "JSONSDK", targets: ["JSONSDK"]), .library(name: "XMLSDK", targets: ["XMLSDK"])],
    targets: [
        .target(
            name: "JSONSDK",
            dependencies: ["cjson"],
            path: ".",
            sources: ["json/src/JSONSDK.c"],
            publicHeadersPath: "json/include",
            cSettings: [.headerSearchPath("SwiftPMFetchContent/json_vendor")],
            linkerSettings: []
        ),
        .target(
            name: "XMLSDK",
            dependencies: ["pugixml_static"],
            path: ".",
            sources: ["xml/src/XMLSDK.cpp"],
            publicHeadersPath: "xml/include",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: []
        ),
        .target(
            name: "cjson",
            path: ".",
            sources: ["SwiftPMFetchContent/json_vendor/cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("CJSON_API_VISIBILITY"), .define("CJSON_EXPORT_SYMBOLS"), .define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        ),
        .target(
            name: "pugixml_static",
            path: ".",
            sources: ["SwiftPMFetchContent/pugi_vendor/src/pugixml.cpp"],
            publicHeadersPath: "SwiftPMHeaders/pugixml_static",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/pugi_vendor/src")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ],
    cxxLanguageStandard: .cxx17
)
