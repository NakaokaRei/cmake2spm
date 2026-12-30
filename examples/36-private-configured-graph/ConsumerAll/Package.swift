// swift-tools-version: 5.9
import PackageDescription
let products: [Target.Dependency] = [
    .product(name: "Root", package: "all"), .product(name: "Middle", package: "all"),
    .product(name: "Leaf", package: "all")
]
let package = Package(name: "ConsumerAll", dependencies: [.package(path: "../all")],
    targets: [.executableTarget(name: "SwiftConsumer", dependencies: products),
              .executableTarget(name: "CConsumer", dependencies: products)])
