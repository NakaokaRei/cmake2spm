// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "PNG",
    products: [.library(name: "PNG", targets: ["PNG"])],
    targets: [
        .target(
            name: "PNG",
            path: ".",
            sources: ["png.c", "pngerror.c", "pngget.c", "pngmem.c", "pngpread.c", "pngread.c", "pngrio.c", "pngrtran.c", "pngrutil.c", "pngset.c", "pngtrans.c", "pngwio.c", "pngwrite.c", "pngwtran.c", "pngwutil.c"],
            publicHeadersPath: "SwiftPMHeaders/PNG",
            cSettings: [.headerSearchPath("."), .define("PNG_INTEL_SSE_OPT", to: "0")],
            linkerSettings: [.linkedLibrary("z"), .linkedLibrary("m")]
        )
    ]
)
