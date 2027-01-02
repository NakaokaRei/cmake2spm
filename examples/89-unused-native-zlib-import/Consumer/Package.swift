// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "PlainConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "PlainLibrary", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "PlainLibrary", package: "staged")])
    ]
)
