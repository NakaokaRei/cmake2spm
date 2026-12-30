// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiFileSetSDK",
    products: [.library(name: "MultiFileSetSDK", targets: ["MultiFileSetSDK"])],
    targets: [
        .target(
            name: "MultiFileSetSDK",
            path: ".",
            sources: ["src/value.cpp"],
            publicHeadersPath: "SwiftPMHeaders/MultiFileSetSDK",
            cxxSettings: [.headerSearchPath("include"), .headerSearchPath("compatibility"), .headerSearchPath("generated"), .headerSearchPath("private")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
