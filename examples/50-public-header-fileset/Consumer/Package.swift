// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "FileSetConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer",
                          dependencies: [.product(name: "FileSetSDK", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer",
                          dependencies: [.product(name: "FileSetSDK", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
