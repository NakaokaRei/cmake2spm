// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "WorkerB",
    products: [.library(name: "WorkerB", targets: ["WorkerB"])],
    targets: [
        .target(
            name: "WorkerA",
            path: ".",
            sources: ["A/a.cpp"],
            publicHeadersPath: "SwiftPMHeaders/WorkerA",
            cxxSettings: [.headerSearchPath("A/include")],
            linkerSettings: []
        ),
        .target(
            name: "WorkerB",
            dependencies: ["WorkerA"],
            path: ".",
            sources: ["B/b.cpp"],
            publicHeadersPath: "B/include",
            cxxSettings: [.headerSearchPath("A/include")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
