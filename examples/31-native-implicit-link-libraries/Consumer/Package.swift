// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "MathConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "MathSDK", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "MathSDK", package: "staged")]),
    ],
    cxxLanguageStandard: .cxx17
)
