// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "Smoke",
    platforms: [.macOS("13.0")],
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "Smoke",
            dependencies: [.product(name: "Top", package: "staged"), .product(name: "TopResources", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)])
    ],
    cxxLanguageStandard: .cxx20
)
