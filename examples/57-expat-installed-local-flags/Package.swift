// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "expat",
    products: [.library(name: "expat", targets: ["expat"])],
    targets: [
        .target(
            name: "expat",
            path: ".",
            sources: ["lib/xmlparse.c", "lib/xmlrole.c", "lib/xmltok.c"],
            publicHeadersPath: "SwiftPMHeaders/expat",
            cSettings: [.headerSearchPath("."), .headerSearchPath("lib"), .unsafeFlags(["-fno-strict-aliasing", "-fvisibility=hidden"])],
            linkerSettings: [.linkedLibrary("m")]
        )
    ],
    cLanguageStandard: .c99
)
