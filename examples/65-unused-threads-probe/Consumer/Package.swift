// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "SplitHeaderConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "SplitDirectoryHeaders", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "SplitDirectoryHeaders", package: "staged")])
    ]
)
