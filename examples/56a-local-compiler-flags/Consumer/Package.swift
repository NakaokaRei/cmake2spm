// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "LocalFlagsConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "LocalFlags", package: "staged")]),
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "LocalFlags", package: "staged")])
    ])
