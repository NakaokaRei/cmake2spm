// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Wrapper",
    platforms: [.iOS("16.0")],
    products: [.library(name: "Wrapper", targets: ["Wrapper"])],
    targets: [
        .target(
            name: "Offset",
            path: ".",
            sources: ["offset/offset.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Offset",
            cxxSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .target(
            name: "Wrapper",
            dependencies: ["PugiBinary", "Offset"],
            path: ".",
            sources: ["wrapper.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
