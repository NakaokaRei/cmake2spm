// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "SDK",
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .target(
            name: "First",
            path: ".",
            sources: ["first/first.cpp"],
            publicHeadersPath: "SwiftPMHeaders/First",
            cxxSettings: [.headerSearchPath("first/include")],
            linkerSettings: []
        ),
        .target(
            name: "SDK",
            dependencies: ["First", "Second", "Third"],
            path: ".",
            sources: ["top/top.cpp"],
            publicHeadersPath: "top/include",
            cxxSettings: [.headerSearchPath("first/include"), .headerSearchPath("second/include"), .headerSearchPath("third/include")],
            linkerSettings: []
        ),
        .target(
            name: "Second",
            path: ".",
            sources: ["second/second.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Second",
            cxxSettings: [.headerSearchPath("second/include")],
            linkerSettings: []
        ),
        .target(
            name: "Third",
            path: ".",
            sources: ["third/third.cpp"],
            publicHeadersPath: "SwiftPMHeaders/Third",
            cxxSettings: [.headerSearchPath("third/include")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx20
)
