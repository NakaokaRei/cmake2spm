// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "libcbor",
    products: [.library(name: "cbor", targets: ["cbor"])],
    targets: [
        .target(
            name: "cbor",
            path: ".",
            sources: ["src/allocators.c", "src/cbor.c", "src/cbor/arrays.c", "src/cbor/bytestrings.c", "src/cbor/callbacks.c", "src/cbor/common.c", "src/cbor/encoding.c", "src/cbor/floats_ctrls.c", "src/cbor/internal/builder_callbacks.c", "src/cbor/internal/encoders.c", "src/cbor/internal/loaders.c", "src/cbor/internal/memory_utils.c", "src/cbor/internal/stack.c", "src/cbor/internal/unicode.c", "src/cbor/ints.c", "src/cbor/maps.c", "src/cbor/serialization.c", "src/cbor/streaming.c", "src/cbor/strings.c", "src/cbor/tags.c"],
            publicHeadersPath: "SwiftPMHeaders/cbor",
            cSettings: [.headerSearchPath("src"), .headerSearchPath("."), .define("CBOR_HAS_BUILTIN_UNREACHABLE"), .define("CBOR_HAS_NODISCARD_ATTRIBUTE")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c17
)
