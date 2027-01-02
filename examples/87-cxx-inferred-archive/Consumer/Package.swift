// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "PugiArchiveConsumer",
    platforms: [.macOS("11.0"), .iOS("16.0")],
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(
            name: "CppSmoke",
            dependencies: [.product(name: "PugiArchive", package: "staged")]
        ),
        .executableTarget(
            name: "SwiftSmoke",
            dependencies: [.product(name: "PugiArchive", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]
        )
    ],
    cxxLanguageStandard: .cxx17
)
