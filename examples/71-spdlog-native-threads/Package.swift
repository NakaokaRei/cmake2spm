// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "spdlog",
    products: [.library(name: "spdlog", targets: ["spdlog"])],
    targets: [
        .target(
            name: "spdlog",
            path: ".",
            sources: ["src/async.cpp", "src/bundled_fmtlib_format.cpp", "src/cfg.cpp", "src/color_sinks.cpp", "src/file_sinks.cpp", "src/spdlog.cpp", "src/stdout_sinks.cpp"],
            publicHeadersPath: "include",
            cxxSettings: [.define("SPDLOG_COMPILED_LIB"), .define("SPDLOG_FWRITE_UNLOCKED")],
            linkerSettings: []
        )
    ],
    cxxLanguageStandard: .cxx17
)
