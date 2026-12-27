// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "MultiFetchConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "Alpha", package: "staged"), .product(name: "Beta", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [
            .product(name: "Alpha", package: "staged"), .product(name: "Beta", package: "staged")])
    ]
)
