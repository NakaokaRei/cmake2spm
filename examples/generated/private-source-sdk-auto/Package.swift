// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PrivateSourceSDK",
    products: [.library(name: "Detail", targets: ["Detail"]), .library(name: "SDK", targets: ["SDK"]), .library(name: "Transform", targets: ["Transform"])],
    targets: [
        .target(
            name: "Detail_cmake2spm_impl",
            path: "detail",
            sources: ["src/Detail.c"],
            publicHeadersPath: "SwiftPMHeaders/Detail",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        ),
        .target(
            name: "Detail",
            dependencies: ["Detail_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/Detail",
            sources: ["shim.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["Transform_cmake2spm_impl"],
            path: "sdk",
            sources: ["src/SDK.c"],
            publicHeadersPath: "SwiftPMHeaders/SDK",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Transform")],
            linkerSettings: []
        ),
        .target(
            name: "Transform_cmake2spm_impl",
            dependencies: ["Detail_cmake2spm_impl"],
            path: "transform",
            sources: ["src/Transform.c"],
            publicHeadersPath: "SwiftPMHeaders/Transform",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Transform"), .headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        ),
        .target(
            name: "Transform",
            dependencies: ["Transform_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/Transform",
            sources: ["shim.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
