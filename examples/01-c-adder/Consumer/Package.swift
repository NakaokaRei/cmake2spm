// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "Consumer",
    dependencies: [.package(path: "../CAdder")],
    targets: [.executableTarget(
        name: "Consumer",
        dependencies: [.product(name: "CAdder", package: "CAdder")]
    )]
)
