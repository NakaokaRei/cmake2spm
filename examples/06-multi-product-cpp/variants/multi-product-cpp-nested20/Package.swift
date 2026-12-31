// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiProductCppSDK",
    products: [.library(name: "Detail", targets: ["Detail"]), .library(name: "Hidden", targets: ["Hidden"]), .library(name: "RootA", targets: ["RootA"]), .library(name: "RootB", targets: ["RootB"]), .library(name: "Shared", targets: ["Shared"])],
    targets: [
        .target(
            name: "Detail_cmake2spm_impl",
            path: "detail",
            sources: ["src/Detail.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Detail",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        ),
        .target(
            name: "Detail",
            dependencies: ["Detail_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/Detail",
            sources: ["shim.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Hidden_cmake2spm_impl",
            dependencies: ["Detail_cmake2spm_impl"],
            path: "hidden",
            sources: ["src/HiddenNested.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Hidden",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Hidden"), .headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        ),
        .target(
            name: "Hidden",
            dependencies: ["Hidden_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/Hidden",
            sources: ["shim.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "RootA",
            dependencies: ["Shared"],
            path: "roota",
            sources: ["src/RootA.cpp"],
            publicHeadersPath: "SwiftPMHeaders/RootA",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "RootB",
            dependencies: ["Shared"],
            path: "rootb",
            sources: ["src/RootB.cpp"],
            publicHeadersPath: "SwiftPMHeaders/RootB",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "Shared",
            dependencies: ["Hidden_cmake2spm_impl"],
            path: "shared",
            sources: ["src/Shared.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Shared",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Hidden")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx20
)
