// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "ThreadGraphConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CppConsumer", dependencies: [.product(name: "WorkerB", package: "staged")]),
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "WorkerB", package: "staged")])
    ],
    cxxLanguageStandard: .cxx17
)
