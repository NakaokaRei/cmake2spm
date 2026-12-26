// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "HiddenConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Hidden", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "Hidden", package: "staged")])
    ],
    cxxLanguageStandard: .cxx20
)
