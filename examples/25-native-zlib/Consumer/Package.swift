// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "ZlibConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ZlibSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "ZlibSDK", package: "staged")])
    ]
)
