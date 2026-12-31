// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MembershipSDK",
    products: [.library(name: "MembershipSDK", targets: ["MembershipSDK"])],
    targets: [
        .target(
            name: "MembershipSDK",
            path: ".",
            sources: ["value.c"],
            publicHeadersPath: "SwiftPMHeaders/MembershipSDK",
            cSettings: [.headerSearchPath("include")],
            linkerSettings: []
        )
    ]
)
