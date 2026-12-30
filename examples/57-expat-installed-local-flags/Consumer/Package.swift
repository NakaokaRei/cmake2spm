// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "ExpatConsumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "CConsumer", dependencies: [.product(name: "expat", package: "staged")]),
              .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "expat", package: "staged")])])
