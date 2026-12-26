// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "CombinedConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "RootA", package: "staged"), .product(name: "RootB", package: "staged"), .product(name: "Hidden", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "RootA", package: "staged"), .product(name: "RootB", package: "staged"), .product(name: "Hidden", package: "staged")])
    ],
    cxxLanguageStandard: .cxx20
)
