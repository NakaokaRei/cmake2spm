// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "double-conversion",
    products: [.library(name: "double_conversion", targets: ["double_conversion"])],
    targets: [
        .target(
            name: "double_conversion",
            path: ".",
            sources: ["double-conversion/bignum-dtoa.cc", "double-conversion/bignum.cc", "double-conversion/cached-powers.cc", "double-conversion/double-to-string.cc", "double-conversion/fast-dtoa.cc", "double-conversion/fixed-dtoa.cc", "double-conversion/string-to-double.cc", "double-conversion/strtod.cc"],
            publicHeadersPath: "SwiftPMHeaders/double_conversion",
            cxxSettings: [.headerSearchPath(".")],
            linkerSettings: [.linkedLibrary("m", .when(platforms: [.linux]))]
        )
    ],
    cxxLanguageStandard: .cxx17
)
