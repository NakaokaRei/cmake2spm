// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "LibspngConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "spng_static", package: "staged")]),
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "spng_static", package: "staged")])
    ]
)
