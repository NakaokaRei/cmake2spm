// swift-tools-version: 5.9
import PackageDescription

let package = Package(name: "LibXml2Consumer", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "CConsumer", dependencies: [.product(name: "LibXml2", package: "staged")]),
              .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "LibXml2", package: "staged")])])
