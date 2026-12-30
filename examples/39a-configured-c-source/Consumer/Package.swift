// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ConfiguredSourceSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "ConfiguredSourceSDK", package: "staged")])
    ])
