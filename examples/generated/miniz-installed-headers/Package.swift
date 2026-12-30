// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "miniz",
    products: [.library(name: "miniz", targets: ["miniz"])],
    targets: [
        .target(
            name: "miniz",
            path: ".",
            sources: ["miniz.c", "miniz_tdef.c", "miniz_tinfl.c", "miniz_zip.c"],
            publicHeadersPath: "SwiftPMHeaders/miniz",
            cSettings: [.headerSearchPath("."), .define("_GNU_SOURCE")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .gnu90
)
