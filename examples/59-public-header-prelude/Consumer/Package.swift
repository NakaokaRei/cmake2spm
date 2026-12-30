// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "JPEGConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .target(name: "JPEGBridge", dependencies: [.product(name: "jpeg_static", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: ["JPEGBridge"]),
        .executableTarget(name: "SwiftConsumer", dependencies: ["JPEGBridge", .product(name: "jpeg_static", package: "staged")])
    ])
