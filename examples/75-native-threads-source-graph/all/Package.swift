// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ThreadGraph",
    products: [.library(name: "WorkerA", targets: ["WorkerA"]), .library(name: "WorkerB", targets: ["WorkerB"])],
    targets: [
        .target(
            name: "WorkerA_cmake2spm_impl",
            path: "A",
            sources: ["a.cpp"],
            publicHeadersPath: "SwiftPMHeaders/WorkerA",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/WorkerA")],
            linkerSettings: []
        ),
        .target(
            name: "WorkerA",
            dependencies: ["WorkerA_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/WorkerA",
            sources: ["shim.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "WorkerB",
            dependencies: ["WorkerA_cmake2spm_impl"],
            path: "B",
            sources: ["b.cpp"],
            publicHeadersPath: "SwiftPMHeaders/WorkerB",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/WorkerA")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
