// swift-tools-version: 5.9
import PackageDescription

let package = Package(name: "CaresConsumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "CConsumer", dependencies: [.product(name: "c_ares", package: "staged")]),
              .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "c_ares", package: "staged")])])
