// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "NestedConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "NestedSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "NestedSDK", package: "staged")])
    ]
)
