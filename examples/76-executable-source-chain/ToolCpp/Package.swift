// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ChainTool",
    products: [.executable(name: "ChainTool", targets: ["ChainTool"])],
    targets: [
        .executableTarget(
            name: "ChainTool",
            dependencies: ["One"],
            path: ".",
            sources: ["cli/main.cpp"],
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Four",
            path: ".",
            sources: ["four/four.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Four",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "One",
            dependencies: ["Two"],
            path: ".",
            sources: ["one/one.cpp"],
            publicHeadersPath: "SwiftPMHeaders/One",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Three",
            dependencies: ["Four"],
            path: ".",
            sources: ["three/three.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Three",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Two",
            dependencies: ["Three"],
            path: ".",
            sources: ["two/two.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Two",
            cxxSettings: [],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
