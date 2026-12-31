// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "DeepTool",
    products: [.executable(name: "DeepTool", targets: ["DeepTool"])],
    targets: [
        .executableTarget(
            name: "DeepTool",
            dependencies: ["Lib5"],
            path: ".",
            sources: ["tool/main.c"],
            cSettings: [.headerSearchPath("lib5/include")],
            linkerSettings: []
        ),
        .target(
            name: "Lib1",
            dependencies: ["xxhash"],
            path: ".",
            sources: ["lib1/lib1.c"],
            publicHeadersPath: "SwiftPMHeaders/Lib1",
            cSettings: [.headerSearchPath("lib1/include"), .headerSearchPath("xxhash")],
            linkerSettings: []
        ),
        .target(
            name: "Lib2",
            dependencies: ["Lib1"],
            path: ".",
            sources: ["lib2/lib2.c"],
            publicHeadersPath: "SwiftPMHeaders/Lib2",
            cSettings: [.headerSearchPath("lib2/include"), .headerSearchPath("lib1/include")],
            linkerSettings: []
        ),
        .target(
            name: "Lib3",
            dependencies: ["Lib2"],
            path: ".",
            sources: ["lib3/lib3.c"],
            publicHeadersPath: "SwiftPMHeaders/Lib3",
            cSettings: [.headerSearchPath("lib3/include"), .headerSearchPath("lib2/include")],
            linkerSettings: []
        ),
        .target(
            name: "Lib4",
            dependencies: ["Lib3"],
            path: ".",
            sources: ["lib4/lib4.c"],
            publicHeadersPath: "SwiftPMHeaders/Lib4",
            cSettings: [.headerSearchPath("lib4/include"), .headerSearchPath("lib3/include")],
            linkerSettings: []
        ),
        .target(
            name: "Lib5",
            dependencies: ["Lib4"],
            path: ".",
            sources: ["lib5/lib5.c"],
            publicHeadersPath: "SwiftPMHeaders/Lib5",
            cSettings: [.headerSearchPath("lib5/include"), .headerSearchPath("lib4/include")],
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
