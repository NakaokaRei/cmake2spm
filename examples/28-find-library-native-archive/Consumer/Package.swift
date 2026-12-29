// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "Consumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "FindArchiveSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "FindArchiveSDK", package: "staged")])
    ]
)
