// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "JanssonConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "jansson", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "jansson", package: "staged")])
    ])
