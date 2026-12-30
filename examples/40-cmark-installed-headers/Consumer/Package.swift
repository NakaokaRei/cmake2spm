// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "CMarkConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "cmark", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "cmark", package: "staged")])
    ])
