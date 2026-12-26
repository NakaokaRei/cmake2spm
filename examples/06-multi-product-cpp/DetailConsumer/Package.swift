// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "DetailConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "Detail", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "Detail", package: "staged")])
    ],
    cxxLanguageStandard: .cxx20
)
