// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LibyamlConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "yaml", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "yaml", package: "staged")])
    ])
