// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "MinizConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "miniz", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "miniz", package: "staged")])
    ])
