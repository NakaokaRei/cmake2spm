// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LibpngConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "PNG", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "PNG", package: "staged")])
    ])
