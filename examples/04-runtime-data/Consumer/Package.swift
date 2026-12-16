// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "RuntimeDataConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(
            name: "Consumer",
            dependencies: [
                .product(name: "RuntimeData", package: "staged"),
                .product(name: "RuntimeDataResources", package: "staged"),
            ]
        ),
    ]
)
