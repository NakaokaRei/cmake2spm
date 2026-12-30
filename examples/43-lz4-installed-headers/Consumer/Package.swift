// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LZ4Consumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "lz4_static", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "lz4_static", package: "staged")])
    ])
