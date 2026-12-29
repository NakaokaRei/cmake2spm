// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LiboggConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ogg", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "ogg", package: "staged")])
    ])
