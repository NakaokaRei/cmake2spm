// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "DefaultAppleArchivesConsumer",
    platforms: [.macOS("11.0")],
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "CppSmoke", dependencies: [
            .product(name: "PugiArchive", package: "staged"),
            .product(name: "Standalone", package: "staged")
        ]),
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "PugiArchive", package: "staged"),
            .product(name: "Standalone", package: "staged")
        ], swiftSettings: [.interoperabilityMode(.Cxx)])
    ],
    cxxLanguageStandard: .cxx17
)
