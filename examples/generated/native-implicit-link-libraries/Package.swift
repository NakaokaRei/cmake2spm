// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MathSDK",
    products: [.library(name: "MathSDK", targets: ["MathSDK"])],
    targets: [
        .target(
            name: "MathSDK",
            path: ".",
            sources: ["math.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: [.linkedLibrary("m", .when(platforms: [.linux]))]
        )
    ],
    cxxLanguageStandard: .cxx17
)
