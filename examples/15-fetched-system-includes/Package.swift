// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "TestSDK",
    products: [.library(name: "TestSDK", targets: ["TestSDK"])],
    targets: [
        .target(
            name: "TestSDK",
            dependencies: ["gtest"],
            path: ".",
            sources: ["src/TestSDK.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest")],
            linkerSettings: []
        ),
        .target(
            name: "gtest",
            path: ".",
            sources: ["SwiftPMFetchContent/gtest_vendor/googletest/src/gtest-all.cc"],
            publicHeadersPath: "SwiftPMHeaders/gtest",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest"), .define("GTEST_HAS_PTHREAD", to: "0")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ],
    cxxLanguageStandard: .cxx17
)
