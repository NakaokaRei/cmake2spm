// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "PublicConfiguredCppConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer",
            dependencies: [.product(name: "Root", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "Root", package: "staged")])
    ], cxxLanguageStandard: .cxx20)
