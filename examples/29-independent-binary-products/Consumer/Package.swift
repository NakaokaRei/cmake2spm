// swift-tools-version: 6.2
import PackageDescription
let package = Package(
    name: "BinaryProductsConsumer",
    platforms: [.macOS(.v11), .iOS(.v16)],
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "One", package: "staged"),
            .product(name: "Two", package: "staged"),
            .product(name: "Standalone", package: "staged"),
        ]),
        .executableTarget(name: "CConsumer", dependencies: [
            .product(name: "One", package: "staged"),
            .product(name: "Two", package: "staged"),
            .product(name: "Standalone", package: "staged"),
        ]),
    ]
)
