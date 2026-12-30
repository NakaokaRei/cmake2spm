// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "cmark",
    products: [.library(name: "cmark", targets: ["cmark"])],
    targets: [
        .target(
            name: "cmark",
            path: ".",
            sources: ["src/blocks.c", "src/buffer.c", "src/cmark.c", "src/cmark_ctype.c", "src/commonmark.c", "src/houdini_href_e.c", "src/houdini_html_e.c", "src/houdini_html_u.c", "src/html.c", "src/inlines.c", "src/iterator.c", "src/latex.c", "src/man.c", "src/node.c", "src/references.c", "src/render.c", "src/scanners.c", "src/utf8.c", "src/xml.c"],
            publicHeadersPath: "SwiftPMHeaders/cmark",
            cSettings: [.headerSearchPath("src"), .define("CMARK_STATIC_DEFINE")],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c99
)
