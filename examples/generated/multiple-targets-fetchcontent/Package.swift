// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiFetchedSDK",
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .target(
            name: "Inner",
            path: ".",
            sources: ["vendor/tiny/inner/src/Inner.c"],
            publicHeadersPath: "SwiftPMHeaders/Inner",
            cSettings: [.headerSearchPath("vendor/tiny/inner/include")],
            linkerSettings: []
        ),
        .target(
            name: "Outer",
            dependencies: ["Inner"],
            path: ".",
            sources: ["vendor/tiny/outer/src/Outer.c"],
            publicHeadersPath: "SwiftPMHeaders/Outer",
            cSettings: [.headerSearchPath("vendor/tiny/outer/include"), .headerSearchPath("vendor/tiny/inner/include")],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["Outer"],
            path: ".",
            sources: ["src/SDK.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("vendor/tiny/outer/include"), .headerSearchPath("vendor/tiny/inner/include")],
            linkerSettings: []
        )
    ]
)
