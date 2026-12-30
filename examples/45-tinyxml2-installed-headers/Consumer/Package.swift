// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "TinyXMLConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "tinyxml2", package: "staged")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "tinyxml2", package: "staged")]),
    ],
    cxxLanguageStandard: .cxx17
)
