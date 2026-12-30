// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "MembershipConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer",
                          dependencies: [.product(name: "MembershipSDK", package: "staged")]),
        .executableTarget(name: "CConsumer",
                          dependencies: [.product(name: "MembershipSDK", package: "staged")])
    ]
)
