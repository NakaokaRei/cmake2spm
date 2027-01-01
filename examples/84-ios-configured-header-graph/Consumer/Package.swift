// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "PugiConfiguredSmoke", platforms: [.iOS("16.0")],
    dependencies: [.package(path: "../generated")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "generated")])],
    cxxLanguageStandard: .cxx17)
