// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "PublicConfiguredConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Root", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "Root", package: "staged")])
    ])
