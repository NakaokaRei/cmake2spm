// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "CJSONGraphConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "cjson_utils", package: "staged")]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "cjson_utils", package: "staged")])
    ])
