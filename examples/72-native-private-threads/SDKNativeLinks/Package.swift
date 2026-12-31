// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ThreadedWorker",
    products: [.library(name: "ThreadedWorker", targets: ["ThreadedWorker"])],
    targets: [
        .target(
            name: "ThreadedWorker",
            path: ".",
            sources: ["worker.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: [.linkedLibrary("rt", .when(platforms: [.linux])), .linkedLibrary("pthread", .when(platforms: [.linux]))]
        )
    ],
    cxxLanguageStandard: .cxx17
)
