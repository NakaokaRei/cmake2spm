// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "ArchiveConsumer",
    platforms: [.iOS("16.0")],
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ArchiveSDK", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "ArchiveSDK", package: "staged")])
    ]
)
