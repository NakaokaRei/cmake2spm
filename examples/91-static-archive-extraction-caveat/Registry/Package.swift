// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "ArchiveExtraction",
    products: [.library(name: "registry", targets: ["registry"])],
    targets: [
        .target(
            name: "registry",
            path: ".",
            sources: ["api.cpp", "registration.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [.define("REGISTRATION_GROUP", to: "1")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .gnucxx17
)
