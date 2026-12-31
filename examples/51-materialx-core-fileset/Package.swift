// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "MaterialX",
    products: [.library(name: "MaterialXCore", targets: ["MaterialXCore"])],
    targets: [
        .target(
            name: "MaterialXCore",
            path: ".",
            sources: ["source/MaterialXCore/Definition.cpp", "source/MaterialXCore/Document.cpp", "source/MaterialXCore/Element.cpp", "source/MaterialXCore/Geom.cpp", "source/MaterialXCore/Interface.cpp", "source/MaterialXCore/Look.cpp", "source/MaterialXCore/Material.cpp", "source/MaterialXCore/Node.cpp", "source/MaterialXCore/Property.cpp", "source/MaterialXCore/Traversal.cpp", "source/MaterialXCore/Types.cpp", "source/MaterialXCore/Unit.cpp", "source/MaterialXCore/Util.cpp", "source/MaterialXCore/Value.cpp", "source/MaterialXCore/Variant.cpp", "source/MaterialXCore/Version.cpp"],
            publicHeadersPath: "SwiftPMHeaders/MaterialXCore",
            cxxSettings: [.headerSearchPath("source"), .define("MATERIALX_CORE_EXPORTS"), .define("MATERIALX_TEST_RENDER")],
            linkerSettings: [.linkedLibrary("dl")]
        )
    ],
    cxxLanguageStandard: .cxx17
)
