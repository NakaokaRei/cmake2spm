// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "ThreadConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "ThreadedWorker", package: "staged")]),
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "ThreadedWorker", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
