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
            sources: ["src/worker.cpp"],
            publicHeadersPath: "src/include",
            cxxSettings: [],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
