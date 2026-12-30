// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "ConsumerMixed", dependencies: [.package(path: "../mixed")],
    targets: [.executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Root", package: "mixed")]),
              .executableTarget(name: "CConsumer", dependencies: [.product(name: "Root", package: "mixed")])])
