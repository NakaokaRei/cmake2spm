// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "PublicFetchCppConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Omega", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "Omega", package: "staged")]),
        .executableTarget(name: "AlphaConsumer", dependencies: [.product(name: "Alpha", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)])
    ],
    cxxLanguageStandard: .cxx17
)
