// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "libxml2",
    products: [.library(name: "LibXml2", targets: ["LibXml2"])],
    targets: [
        .target(
            name: "LibXml2",
            path: ".",
            sources: ["HTMLparser.c", "HTMLtree.c", "SAX2.c", "buf.c", "c14n.c", "catalog.c", "chvalid.c", "debugXML.c", "dict.c", "encoding.c", "entities.c", "error.c", "globals.c", "hash.c", "list.c", "parser.c", "parserInternals.c", "pattern.c", "relaxng.c", "schematron.c", "threads.c", "tree.c", "uri.c", "valid.c", "xinclude.c", "xlink.c", "xmlIO.c", "xmlmemory.c", "xmlreader.c", "xmlregexp.c", "xmlsave.c", "xmlschemas.c", "xmlschemastypes.c", "xmlstring.c", "xmlunicode.c", "xmlwriter.c", "xpath.c", "xpointer.c"],
            publicHeadersPath: "SwiftPMHeaders/LibXml2",
            cSettings: [.headerSearchPath("."), .headerSearchPath("include")],
            linkerSettings: [.linkedLibrary("m")]
        )
    ],
    cLanguageStandard: .gnu11
)
