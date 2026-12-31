// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiJSON",
    products: [.library(name: "Alpha", targets: ["Alpha"]), .library(name: "Beta", targets: ["Beta"]), .library(name: "Delta", targets: ["Delta"]), .library(name: "Gamma", targets: ["Gamma"]), .library(name: "Omega", targets: ["Omega"])],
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
            dependencies: ["Alpha"],
            path: ".",
            sources: ["beta/src/Beta.c"],
            publicHeadersPath: "beta/include",
            cSettings: [.headerSearchPath("alpha/include")],
            linkerSettings: []
        ),
        .target(
            name: "Delta",
            dependencies: ["Alpha"],
            path: ".",
            sources: ["delta/src/Delta.c"],
            publicHeadersPath: "delta/include",
            cSettings: [.headerSearchPath("alpha/include")],
            linkerSettings: []
        ),
        .target(
            name: "Gamma",
            dependencies: ["Beta"],
            path: ".",
            sources: ["gamma/src/Gamma.c"],
            publicHeadersPath: "gamma/include",
            cSettings: [.headerSearchPath("beta/include"), .headerSearchPath("alpha/include")],
            linkerSettings: []
        ),
        .target(
            name: "Omega",
            dependencies: ["Gamma", "Delta"],
            path: ".",
            sources: ["omega/src/Omega.c"],
            publicHeadersPath: "omega/include",
            cSettings: [.headerSearchPath("gamma/include"), .headerSearchPath("beta/include"), .headerSearchPath("alpha/include"), .headerSearchPath("delta/include")],
            linkerSettings: []
        ),
        .target(
            name: "cjson",
            path: ".",
            sources: ["SwiftPMFetchContent/json_vendor/cJSON.c"],
            publicHeadersPath: "SwiftPMHeaders/cjson",
            cSettings: [.define("ENABLE_LOCALES")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ]
)
