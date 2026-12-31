// swift-tools-version: 5.9
import PackageDescription
let dependencies: [Target.Dependency] = [
    .product(name: "WorkerA", package: "staged"),
    .product(name: "WorkerB", package: "staged"),
    .product(name: "WorkerC", package: "staged")
]
let package = Package(
    name: "MultipleThreadConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CppConsumer", dependencies: dependencies),
        .executableTarget(name: "SwiftConsumer", dependencies: dependencies, swiftSettings: [.interoperabilityMode(.Cxx)])
    ],
    cxxLanguageStandard: .cxx17
)
