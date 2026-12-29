// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "yaml",
    products: [.library(name: "yaml", targets: ["yaml"])],
    targets: [
        .target(
            name: "yaml",
            path: ".",
            sources: ["src/api.c", "src/dumper.c", "src/emitter.c", "src/loader.c", "src/parser.c", "src/reader.c", "src/scanner.c", "src/writer.c"],
            publicHeadersPath: "include",
            cSettings: [.define("HAVE_CONFIG_H"), .define("YAML_DECLARE_STATIC")],
            linkerSettings: []
        )
    ]
)
