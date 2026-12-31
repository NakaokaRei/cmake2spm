// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MultiThreads",
    products: [.library(name: "WorkerA", targets: ["WorkerA"]), .library(name: "WorkerB", targets: ["WorkerB"])],
    targets: [
        .target(
            name: "WorkerA",
            path: ".",
            sources: ["A/a.cpp"],
            publicHeadersPath: "A/include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "WorkerB",
            path: ".",
            sources: ["B/b.cpp"],
            publicHeadersPath: "B/include",
            cxxSettings: [],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
