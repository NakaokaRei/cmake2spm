// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "TestSDKConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "TestSDK", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "TestSDK", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
