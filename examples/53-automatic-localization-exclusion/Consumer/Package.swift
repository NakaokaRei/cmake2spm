// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "LocalizedConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "Consumer",
                          dependencies: [.product(name: "LocalizedSDK", package: "staged")])
    ]
)
