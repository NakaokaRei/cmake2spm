// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "RawZlibConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "RawZlibSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "RawZlibSDK", package: "staged")])
    ]
)
