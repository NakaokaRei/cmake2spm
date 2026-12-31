// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "LocalFlags",
    products: [.library(name: "LocalFlags", targets: ["LocalFlags"])],
    targets: [
        .target(
            name: "LocalFlags",
            path: ".",
            sources: ["value.c"],
            publicHeadersPath: "include",
            cSettings: [.unsafeFlags(["-fno-strict-aliasing", "-fvisibility=hidden"])],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c99
)
