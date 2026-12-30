// swift-tools-version: 5.9
import PackageDescription

let package = Package(name: "LibdeflateConsumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "CConsumer", dependencies: [.product(name: "libdeflate_static", package: "staged")]),
              .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "libdeflate_static", package: "staged")])])
