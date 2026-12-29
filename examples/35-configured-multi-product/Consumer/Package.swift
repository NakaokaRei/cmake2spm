// swift-tools-version: 5.9
import PackageDescription
let libraryProducts: [Target.Dependency] = [
    .product(name: "Left", package: "staged"),
    .product(name: "Right", package: "staged"),
    .product(name: "Plain", package: "staged")
]
let package = Package(name: "Consumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "SwiftConsumer", dependencies: libraryProducts),
              .executableTarget(name: "CConsumer", dependencies: libraryProducts)])
