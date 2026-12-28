// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "TestSDK",
    products: [.library(name: "TestSDK", targets: ["TestSDK"])],
    targets: [
        .target(
            name: "TestSDK",
            dependencies: ["gmock", "gtest"],
            path: ".",
            sources: ["src/TestSDK.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/gtest_vendor/googlemock/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googlemock"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest")],
            linkerSettings: []
        ),
        .target(
            name: "gmock",
            dependencies: ["gtest"],
            path: ".",
            sources: ["SwiftPMFetchContent/gtest_vendor/googlemock/src/gmock-all.cc"],
            publicHeadersPath: "SwiftPMHeaders/gmock",
            cxxSettings: [.headerSearchPath("SwiftPMFetchContent/gtest_vendor/googlemock/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googlemock"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest/include"), .headerSearchPath("SwiftPMFetchContent/gtest_vendor/googletest"), .define("GTEST_HAS_PTHREAD", to: "0")],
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
