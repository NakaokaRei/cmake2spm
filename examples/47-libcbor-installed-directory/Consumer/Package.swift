// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LibCBORConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "cbor", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "cbor", package: "staged")])
    ])
