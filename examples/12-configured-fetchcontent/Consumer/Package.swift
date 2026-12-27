// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "JSONXMLConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [
            .product(name: "JSONSDK", package: "staged"), .product(name: "XMLSDK", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppConsumer", dependencies: [
            .product(name: "JSONSDK", package: "staged"), .product(name: "XMLSDK", package: "staged")]),
        .executableTarget(name: "SwiftXMLConsumer", dependencies: [.product(name: "XMLSDK", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppXMLConsumer", dependencies: [.product(name: "XMLSDK", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
