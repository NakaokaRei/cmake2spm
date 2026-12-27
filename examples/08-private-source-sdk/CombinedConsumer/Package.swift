// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "CombinedConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "SDK", package: "staged"),
            .product(name: "Transform", package: "staged"),
            .product(name: "Detail", package: "staged"),
        ]),
        .executableTarget(name: "CConsumer", dependencies: [
            .product(name: "SDK", package: "staged"),
            .product(name: "Transform", package: "staged"),
            .product(name: "Detail", package: "staged"),
        ]),
    ]
)
