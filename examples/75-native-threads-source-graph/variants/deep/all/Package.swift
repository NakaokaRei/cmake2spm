// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ThreadGraph",
    products: [.library(name: "WorkerA", targets: ["WorkerA"]), .library(name: "WorkerB", targets: ["WorkerB"]), .library(name: "WorkerC", targets: ["WorkerC"])],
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
            name: "WorkerB_cmake2spm_impl",
            dependencies: ["WorkerA_cmake2spm_impl"],
            path: "B",
            sources: ["b.cpp"],
            publicHeadersPath: "SwiftPMHeaders/WorkerB",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/WorkerB"), .headerSearchPath("SwiftPMPrivateHeaders/WorkerA")],
            linkerSettings: []
        ),
        .target(
            name: "WorkerB",
            dependencies: ["WorkerB_cmake2spm_impl"],
            path: "SwiftPMPrivateProducts/WorkerB",
            sources: ["shim.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [],
            linkerSettings: []
        ),
        .target(
            name: "WorkerC",
            dependencies: ["WorkerB_cmake2spm_impl"],
            path: "C",
            sources: ["c.cpp"],
            publicHeadersPath: "SwiftPMHeaders/WorkerC",
            cxxSettings: [.headerSearchPath("SwiftPMPrivateHeaders/WorkerB")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
