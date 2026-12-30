// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "MaterialXConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CppConsumer",
                          dependencies: [.product(name: "MaterialXCore", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
