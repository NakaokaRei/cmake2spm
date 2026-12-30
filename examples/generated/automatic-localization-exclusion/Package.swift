// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "LocalizedSDK",
    products: [.library(name: "LocalizedSDK", targets: ["LocalizedSDK"])],
    targets: [
        .target(
            name: "LocalizedSDK",
            path: ".",
            exclude: ["vendor/locales/en.lproj"],
            sources: ["src/value.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ]
)
