# CLI reference

[Documentation index](README.md)

```text
cmake2spm PROJECT --list-targets [CMake options]
cmake2spm PROJECT TARGET HEADER_MODE [conversion options]
cmake2spm PROJECT TARGET --executable [conversion options]
cmake2spm PROJECT [TARGET ...] [--stage-dir NEW_DIR | --print-manifest] [CMake options]
cmake2spm --help
```

`PROJECT` is the package root. `TARGET` is the configured CMake target name,
not necessarily the name of the project directory. These are command-line
paths and names; use quotes for shell arguments with spaces. Paths supplied
inside a project are relative to the package root unless otherwise stated in
the linked guide.

## Create an XCFramework from static archives

`cmake2spm xcframework --check|--create OUTPUT.xcframework SDK ARCHIVE.a HEADERS [SDK ARCHIVE.a HEADERS ...]`

Use `auto` as the SDK to detect macOS, iOS device, or iOS Simulator from every
member of each thin arm64 archive. Mixed-platform archives and archives without
an unambiguous modern Mach-O deployment record are rejected.

See [pack static archives](dependencies.md#pack-static-archives-into-an-xcframework)
for supported inputs, platforms, and limitations.

## Discovery and CMake configuration

| Argument | What it does |
| --- | --- |
| `--help`, `-h` | Print CLI usage. |
| `--list-targets` | [List CMake targets](conversion.md#find-a-cmake-target-name) without generating a manifest. Accepts the relevant CMake configuration and staging-exclusion options, not conversion modes. |
| `--cmake-source DIR` | Select a CMake source directory inside the package root. |
| `--configuration NAME` | [Select one evaluated configuration](conversion.md#select-a-cmake-configuration), such as Debug. It does not generate a multi-configuration SwiftPM manifest. |
| `-DNAME=VALUE` or `-D NAME=VALUE` | Pass a cache definition to CMake. Repeat as needed. |
| `CMAKE_GENERATOR` | Environment variable for CMake generator selection. See [multi-configuration discovery](conversion.md#select-a-cmake-configuration). |

## Target and manifest

Pass one or more target names without a single-target header or executable
option, or omit the names to select all supported product types. See
[Generate multiple products](conversion.md#generate-multiple-products).
An explicit single-target header mode or `--executable` keeps the existing
single-product behavior.

| Argument | What it does |
| --- | --- |
| `--headers DIR` | Expose a conventional public header directory. |
| `--header FILE` | Generate an explicit Clang module map over named headers. Repeat to list additional files. |
| `--export-header FILE[=DEST]` | Copy named headers into a staged public include directory. Repeat and preserve required relative paths. |
| `--auto-module-header` | Opt in to infer a unique C module entry from a fully reachable nested public header tree; staged/preview standalone static C library; omit target only if one project-owned static library exists. |
| `--module-header FILE` | Generate a Clang module map for one C entry header, relative to the public header directory; preserve the full directory in staged/preview standalone static C conversion. |
| `--public-header-prelude HEADER` | Add an explicitly selected C standard header before exact exported public headers in the generated umbrella (staged/preview). |
| `--auto-headers` | [Infer one public include directory](headers.md#detect-a-public-include-directory) in the supported case. |
| `--private-interfaces` | Accept [proven private header-only INTERFACE dependencies](headers.md#private-header-only-cmake-dependencies), including the narrow [FetchContent executable mode](dependencies.md#bundle-a-pinned-fetchcontent-source-dependency). |
| `--forward-private-interfaces` | Follow a [proven private INTERFACE link](headers.md#combine-public-source-headers-and-private-interface-links) to local static branches or supported mapped static archives. |
| `--export-dependency-headers` | Stage [proven public headers of local static dependencies](headers.md#combine-public-source-headers-and-private-interface-links). With `--narrow-target-path`, also accepts explicitly selected or automatically discovered local static C or same-standard ISO C++17/20 libraries with inferred headers, including a shared PUBLIC dependency or an eligible PRIVATE C or same-standard C++ source library selected as its own product, including nested PRIVATE source links and an existing native math link on a C++ implementation; see [PUBLIC dependency graphs](headers.md#narrow-target-paths-with-public-static-dependencies). |
| `--public-interface-headers` | Accept [supported public header-only INTERFACE graphs](headers.md#public-header-only-cmake-dependencies) with explicit exports. |
| `--executable` | Convert a supported [command-line executable](conversion.md#build-a-cmake-command-line-executable-with-swiftpm); do not pass a header mode. |
| `--module-name NAME` | Override the generated SwiftPM module and product name without renaming the CMake target. |
| `--macos-minimum MAJOR.MINOR[.PATCH]` | Write a macOS deployment version into the SwiftPM manifest. This does not change CMake's selected SDK or configuration. See [the self-build example](getting-started.md#build-cmake2spm-itself-with-swiftpm). |
| `--link-library NAME[@linux\|@macos]` | Add an explicit system library link, optionally restricted to Linux or macOS. Repeat as needed. |
| `--omit-flag=FLAG` | Explicitly omit a compiler flag the converter does not translate. Review the impact first; see the [supported subset](conversion.md#supported-subset). |
| `--preserve-compiler-flag=FLAG` | Preserve an explicitly approved evaluated compiler flag as unsafeFlags (local packages only). |
| `--omit-standard-flags` | Omit selected CMake warning, optimization-level and debug-information flags. SwiftPM chooses its own build settings. Other flags still require explicit handling. |
| `--omit-define NAME` | Omit an existing compile definition from the selected CMake target's SwiftPM settings. Repeat for distinct names. |
| `--define NAME=VALUE` | Replace an existing definition on that target without changing CMake configuration. Repeat for distinct names. |
| `--print-manifest` | [Print the generated manifest](conversion.md#preview-the-manifest) from a disposable copy without persisting a buildable stage. Cannot be combined with `--stage-dir`. |

## External dependencies

| Argument | What it does |
| --- | --- |
| `--package-map FILE` | Map supported CMake imports to [SwiftPM products or XCFrameworks](dependencies.md#map-an-imported-cmake-target-to-a-swiftpm-product), including the documented binary payload cases. |
| `--auto-xcframework` | [Infer and stage a local XCFramework](dependencies.md#infer-a-local-xcframework-without-a-package-map) from directly linked CMake imported static archives, or reuse an existing iOS, eligible static macOS, or versioned dynamic macOS XCFramework when CMake resolves the exact local slice. When packaging, defaults to one arm64 macOS, iOS device, or iOS Simulator slice. One explicitly selected static source library can also combine a proven direct private raw archive and an existing local static XCFramework for one Apple destination. Requires Apple Silicon with Xcode and a staged conversion or preview. For a verified arm64 macOS static XCFramework behind a public source graph, use `--export-dependency-headers` and an explicit macOS deployment minimum. To reuse existing static iOS XCFrameworks across selected or discovered products, omit target-specific header flags. Dynamic XCFramework reuse requires one explicitly selected local static library with one directly linked `PRIVATE` imported `SHARED` dependency. macOS dynamic reuse requires `--stage-dir` and an explicit `CMAKE_OSX_DEPLOYMENT_TARGET`. |
| `--ios-device-and-simulator` | With `--auto-xcframework --stage-dir`, configure CMake for both iOS SDKs and combine matching arm64 slices in one XCFramework. Requires separately built input archives and matching staged packages. |
| `--auto-artifactbundle TRIPLE --artifact-version VERSION` | [Infer and stage a local Linux artifact bundle](dependencies.md#infer-a-local-linux-artifact-bundle) from directly linked CMake imported static archives. Requires a native GNU/Linux destination and staged conversion or preview. |
| `--auto-fetchcontent` | Use CMake to acquire supported [pinned FetchContent payloads](dependencies.md#bundle-a-pinned-fetchcontent-source-dependency) and stage them for SwiftPM. Independent project-owned static libraries may also use proven direct PRIVATE fetched source links in automatic or explicit multiple-product mode. |
| `--treat-fetched-system-includes-as-normal` | Opt in to ordinary SwiftPM header search paths for proven PRIVATE fetched SYSTEM includes and verified shared directories within the same fetched source in staged source products. |
| `--fetchcontent-source NAME=DIR` | Point CMake at a [locally supplied dependency snapshot](dependencies.md#use-an-existing-snapshot-instead). Repeat for each dependency. Mutually exclusive with automatic fetching. Supports automatic or explicit selection of static library products with proven direct PRIVATE fetched links and the limited [local PUBLIC C/C++ source graph](dependencies.md). |
| `--system-zlib` | Link the destination toolchain's [system zlib](dependencies.md#link-the-destination-toolchains-zlib) instead of translating an external package. |
| `--system-sqlite3` | Link [system SQLite3](dependencies.md#link-system-sqlite3) for a standalone static C library with a private SQLite3 dependency. |

## Staging, generated files, and resources

| Argument | What it does |
| --- | --- |
| `--stage-dir NEW_DIR` | Generate a standalone staging copy in a directory that does not already exist; publish the completed package atomically without replacing a competing destination. |
| `--narrow-target-path` | Request a narrower SwiftPM target `path` for static source libraries. Eligible staged or preview multiple-product graphs with proven PUBLIC or PRIVATE static source links use scoped target layouts automatically. Explicit narrow mode retains its existing behavior for PRIVATE-only graphs. Direct PRIVATE links are allowed between separately selected products with existing public header directories. One or more explicitly selected libraries can also use a graph of local static source libraries when every link is proven to be a direct PRIVATE edge in CMake and every target has a path below the package root. The graph may include shared dependencies or multiple levels; dependencies remain internal targets, not products. Omit target names to discover products and their public include directories, or use `--headers DIR` or `--auto-headers` for a single named library. Uses the common project directory of each target's sources and include roots, falling back to `.` for a standalone target when there is no narrower directory. Requires `--stage-dir` or `--print-manifest`. Keeps all staged files. Does not combine with `--target-exclude`. Staged auxiliary inputs are not supported, except for [a proven graph of public static C or C++ dependencies](headers.md#narrow-target-paths-with-public-static-dependencies) using `--export-dependency-headers` (inferred for eligible multiple-product selections with proven direct PUBLIC links), including [proven shared or nested PRIVATE static dependencies](headers.md#keep-a-private-dependency-out-of-public-headers). |
| `--target-exclude DIR` | Keep an existing project-relative directory in the staged copy, but put it in the generated SwiftPM targets’ `exclude` lists; repeat as needed. Use when CMake needs the path but SwiftPM should not scan it. Ordinary automatic discovery can infer unrelated, unreferenced strings-only localization directories for one local root-scoped static library. Requires `--stage-dir` or `--print-manifest`. |
| `--stage-exclude PATH` | Exclude an existing regular file or directory inside the source root from the copy; repeat as needed. Useful for local CMake build directories and checked-in generated manifests. |
| `--generated-header BUILD_HEADER[=STAGED_ALIAS]` | [Stage a configure-generated header](generated-inputs.md#staged-packages-with-generated-headers). |
| `--auto-configured-headers` | Infer existing configure-generated header inputs for one standalone static source library and merge proven public include mirrors. |
| `--generated-source BUILD_SOURCE_FILE` | Stage a supported configure-generated C or C++ source. |
| `--fetch-generated-header NAME` | Include a [configure-generated header from one staged FetchContent dependency](generated-inputs.md#include-a-header-generated-by-one-dependency). Repeat per file. |
| `--prebuilt-header UTILITY=HEADER` | Use a [previously generated or explicitly configure-generated header](generated-inputs.md#use-a-previously-generated-header-from-the-source-tree) in place of a validated build-order utility. |
| `--build-header UTILITY=BUILD_HEADER` | Explicitly [run a validated CMake header utility](generated-inputs.md#explicitly-build-a-header-generating-cmake-utility) in staged conversion or preview; trusted project code only. |
| `--build-header-utility UTILITY` | Infer the declared generated header outputs of a selected trusted utility from exact File API rules; same staging restrictions as `--build-header`. |
| `--resource FILE` | Explicitly [bundle an existing runtime data file](generated-inputs.md#bundle-explicitly-selected-runtime-resources); repeat per file. |
| `--configured-resource BUILD_FILE` | [Bundle an explicit configure-time output](generated-inputs.md#bundle-data-produced-by-cmake-configure), relative to the top-level CMake build directory; repeat per file. |
| `--resource-dir DIR` | Recursively [bundle existing runtime data files](generated-inputs.md#bundle-explicitly-selected-runtime-resources) from a project subdirectory. |
| `--resource-extension EXT` | Allows an extra final extension for explicitly named `--resource` or `--configured-resource` files. Use a leading dot, for example `.onnx` or `.gz`. Repeat to add more extensions. |


### Linux static library artifact bundles

`cmake2spm artifactbundle --create OUTPUT.artifactbundle TRIPLE ARCHIVE.a HEADERS VERSION [LICENSE]`
packages an existing GNU/Linux archive for use as a [SwiftPM binary target](dependencies.md#package-a-prebuilt-linux-archive-as-an-artifact-bundle).
The command writes a local artifact bundle only, not a package manifest.
