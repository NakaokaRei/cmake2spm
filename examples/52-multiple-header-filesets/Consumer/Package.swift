// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "MultiFileSetConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer",
                          dependencies: [.product(name: "MultiFileSetSDK", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer",
                          dependencies: [.product(name: "MultiFileSetSDK", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
