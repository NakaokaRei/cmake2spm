// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "WorkerC",
    products: [.library(name: "WorkerC", targets: ["WorkerC"])],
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
            publicHeadersPath: "SwiftPMHeaders/WorkerB",
            cxxSettings: [.headerSearchPath("B/include"), .headerSearchPath("A/include")],
            linkerSettings: []
        ),
        .target(
            name: "WorkerC",
            dependencies: ["WorkerB"],
            path: ".",
            sources: ["C/c.cpp"],
            publicHeadersPath: "C/include",
            cxxSettings: [.headerSearchPath("B/include")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
