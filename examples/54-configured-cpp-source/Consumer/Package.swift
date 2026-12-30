// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "ConfiguredCppConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer",
                          dependencies: [.product(name: "ConfiguredCpp", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer",
                          dependencies: [.product(name: "ConfiguredCpp", package: "staged")])
    ],
    cxxLanguageStandard: .cxx20
)
