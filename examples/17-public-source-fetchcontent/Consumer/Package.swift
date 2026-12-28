// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "PublicFetchConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Beta", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "Beta", package: "staged")]),
        .executableTarget(name: "AlphaConsumer", dependencies: [.product(name: "Alpha", package: "staged")])
    ]
)
