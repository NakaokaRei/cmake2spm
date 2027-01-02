// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "WeakHook",
    products: [.library(name: "hooks", targets: ["hooks"])],
    targets: [
        .target(
            name: "hooks",
            path: ".",
            sources: ["api.c", "override.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
