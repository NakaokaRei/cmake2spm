// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "UTF8ProcConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "utf8proc", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "utf8proc", package: "staged")])
    ])
