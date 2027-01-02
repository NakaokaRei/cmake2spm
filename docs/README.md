# cmake2spm documentation

[Project README](../README.md) · [Runnable examples](../examples/README.md)

| What you want to do | Guide |
| --- | --- |
| Install the converter, convert a first project, or rebuild cmake2spm itself from its generated manifest | [Getting started](getting-started.md) |
| List CMake targets, choose Debug or Release input, preview a manifest, or convert a static library, shared library, or command-line executable | [Convert CMake targets](conversion.md) |
| Choose a public header directory, generate an explicit module map, or expose private or public header-only dependencies | [Public headers and header-only dependencies](headers.md) |
| Convert dependencies acquired by FetchContent, map a CMake import to a SwiftPM product or XCFramework, or use system zlib | [External dependencies](dependencies.md) |
| Copy generated configuration headers or C sources, reuse a previously generated header, or bundle runtime data | [Generated files and runtime resources](generated-inputs.md) |
| Find a flag, its allowed inputs, and a detailed example | [CLI reference](cli-reference.md) |
| See tested OSS projects, run verification, or find implementation files | [Compatibility tests and repository layout](testing.md) |
| Track larger upstream C++ projects and known conversion blockers | [Large-project compatibility probes](large-project-compatibility.md) |

## Choose a route for your input

- **C or C++ source built by CMake:** start with [target discovery](conversion.md#find-a-cmake-target-name), then choose the [header layout](headers.md#detect-a-public-include-directory).
- **A library from `find_package()`:** configure CMake successfully first, then [map the imported target explicitly](dependencies.md#map-an-imported-cmake-target-to-a-swiftpm-product). The package URL and product name are not inferred.
- **A CMake dependency fetched from source:** use the [pinned FetchContent mode](dependencies.md#bundle-a-pinned-fetchcontent-source-dependency), or the [local snapshot mode](dependencies.md#use-an-existing-snapshot-instead).
- **An existing Apple binary:** use [XCFramework mapping](dependencies.md#map-local-xcframework-binaries-apple-platforms). For a directly linked macOS arm64 archive, explicitly declare its headers to pack an XCFramework during staging. For a supported imported archive, [infer the mapping](dependencies.md#infer-a-local-xcframework-without-a-package-map) without JSON.
- **Files generated during configuration or data paths needed at runtime:** use the explicit [staging and resource options](generated-inputs.md). Arbitrary build-time generators are not run.

Check the [supported subset](conversion.md#supported-subset) before converting
a new build graph. The guides describe supported combinations; passing flags
individually does not guarantee they work together.
