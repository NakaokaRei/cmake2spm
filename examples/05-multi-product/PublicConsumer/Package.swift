// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "PublicConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "RootA", package: "staged"),
            .product(name: "RootB", package: "staged"),
            .product(name: "Shared", package: "staged")
        ]),
        .executableTarget(name: "CConsumer", dependencies: [
            .product(name: "RootA", package: "staged"),
            .product(name: "RootB", package: "staged"),
            .product(name: "Shared", package: "staged")
        ])
    ]
)
