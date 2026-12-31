// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PrivateSourceSDK",
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .target(
            name: "Detail",
            path: "detail",
            sources: ["src/Detail.c"],
            publicHeadersPath: "SwiftPMHeaders/Detail",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["Transform"],
            path: "sdk",
            sources: ["src/SDK.c"],
            publicHeadersPath: "SwiftPMHeaders/SDK",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Transform")],
            linkerSettings: []
        ),
        .target(
            name: "Transform",
            dependencies: ["Detail"],
            path: "transform",
            sources: ["src/Transform.c"],
            publicHeadersPath: "SwiftPMHeaders/Transform",
            cSettings: [.headerSearchPath("SwiftPMPrivateHeaders/Transform"), .headerSearchPath("SwiftPMPrivateHeaders/Detail")],
            linkerSettings: []
        )
    ]
)
