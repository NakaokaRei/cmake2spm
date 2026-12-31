// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "SpdlogConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .target(name: "SpdlogFacade", dependencies: [.product(name: "spdlog", package: "staged")],
                cxxSettings: [.define("SPDLOG_COMPILED_LIB")]),
        .executableTarget(name: "CppConsumer", dependencies: ["SpdlogFacade"]),
        .executableTarget(name: "SwiftConsumer", dependencies: ["SpdlogFacade"])
    ],
    cxxLanguageStandard: .cxx17
)
