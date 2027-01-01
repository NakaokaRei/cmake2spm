// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Wrapper",
    platforms: [.iOS("16.0")],
    products: [.library(name: "Wrapper", targets: ["Wrapper"])],
    targets: [
        .target(
            name: "Lower",
            dependencies: ["PugiBinary"],
            path: ".",
            sources: ["lower/lower.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Lower",
            cxxSettings: [.headerSearchPath("lower/include")],
            linkerSettings: []
        ),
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
            dependencies: ["Lower", "Side", "Offset"],
            path: ".",
            sources: ["wrapper.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Wrapper",
            cxxSettings: [.headerSearchPath("lower/include"), .headerSearchPath("offset/include")],
            linkerSettings: []
        ),
        .binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework"),
        .binaryTarget(name: "Side", path: "Vendor/Side.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
