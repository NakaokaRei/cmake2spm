// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "DoubleConversionConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .target(name: "Bridge", dependencies: [.product(name: "double_conversion", package: "staged")], publicHeadersPath: "include"),
        .executableTarget(name: "SwiftConsumer", dependencies: ["Bridge"]),
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "double_conversion", package: "staged")]),
    ],
    cxxLanguageStandard: .cxx17
)
