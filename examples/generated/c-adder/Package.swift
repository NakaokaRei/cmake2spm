// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "CAdder",
    products: [.library(name: "CAdder", targets: ["CAdder"])],
    targets: [
        .target(
            name: "CAdder",
            path: ".",
            sources: ["src/adder.c"],
            publicHeadersPath: "include",
            cSettings: [.define("ADDER_BIAS", to: "1")],
            linkerSettings: []
        )
    ]
)
