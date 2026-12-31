// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ImplicitCxx",
    products: [.library(name: "ImplicitCxx", targets: ["ImplicitCxx"])],
    targets: [
        .target(
            name: "ImplicitCxx",
            path: ".",
            sources: ["value.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .gnucxx17
)
