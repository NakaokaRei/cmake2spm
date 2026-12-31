// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "libdeflate",
    products: [.library(name: "libdeflate_static", targets: ["libdeflate_static"])],
    targets: [
        .target(
            name: "libdeflate_static",
            path: ".",
            sources: ["lib/adler32.c", "lib/arm/cpu_features.c", "lib/crc32.c", "lib/deflate_compress.c", "lib/deflate_decompress.c", "lib/gzip_compress.c", "lib/gzip_decompress.c", "lib/utils.c", "lib/x86/cpu_features.c", "lib/zlib_compress.c", "lib/zlib_decompress.c"],
            publicHeadersPath: "SwiftPMHeaders/libdeflate_static",
            cSettings: [.headerSearchPath(".")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .gnu99
)
