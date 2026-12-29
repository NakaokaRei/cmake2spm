// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "ImplicitCxxConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ImplicitCxx", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "ImplicitCxx", package: "staged")]),
    ],
    cxxLanguageStandard: .gnucxx17
)
