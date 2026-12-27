// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "MultiFetchCppConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "Alpha", package: "staged"), .product(name: "Beta", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [
            .product(name: "Alpha", package: "staged"), .product(name: "Beta", package: "staged")])
    ],
    cxxLanguageStandard: .cxx20
)
