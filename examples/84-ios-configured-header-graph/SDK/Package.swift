// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Wrapper",
    platforms: [.iOS("16.0")],
    products: [.library(name: "Wrapper", targets: ["Wrapper"]), .library(name: "WrapperResources", targets: ["WrapperResources"])],
    targets: [
        .target(
            name: "Lower",
            dependencies: ["PugiBinary"],
            path: ".",
            exclude: ["SwiftPMResources", "assets/models/model.xml"],
            sources: ["lower/lower.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Lower",
            cxxSettings: [.headerSearchPath("lower/include"), .headerSearchPath("generated")],
            linkerSettings: []
        ),
        .target(
            name: "Wrapper",
            dependencies: ["Lower"],
            path: ".",
            exclude: ["SwiftPMResources", "assets/models/model.xml"],
            sources: ["wrapper.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Wrapper",
            cxxSettings: [.headerSearchPath("lower/include")],
            linkerSettings: []
        ),
        .target(name: "WrapperResources", path: "SwiftPMResources", resources: [.copy("Data")]),
        .binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")
    ],
    cxxLanguageStandard: .cxx17
)
