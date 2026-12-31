// swift-tools-version: 5.9
import PackageDescription

let package = Package(name: "LibuvConsumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "CConsumer", dependencies: [.product(name: "uv_a", package: "staged")]),
              .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "uv_a", package: "staged")])])
