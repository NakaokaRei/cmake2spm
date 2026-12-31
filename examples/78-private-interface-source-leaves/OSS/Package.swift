// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SDK",
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .target(
            name: "Offset",
            path: ".",
            sources: ["offset/offset.c"],
            publicHeadersPath: "SwiftPMHeaders/Offset",
            cSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["xxhash", "Offset"],
            path: ".",
            sources: ["src/sdk.c"],
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath("xxhash"), .headerSearchPath("offset/include")],
            linkerSettings: []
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
