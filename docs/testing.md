# Compatibility tests and repository layout

[Documentation index](README.md)

## Run the C++ unit tests

From the repository root:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

CTest runs the compile-settings mapper, manifest renderer, and package-map parser directly in C++, with
no Swift toolchain or network requests during the tests. The package-map tests
check Git package metadata, XCFramework mapping syntax, and rejection of invalid
inputs. Compile-settings tests cover ISO/GNU dialects, safe flag omission, macro
replacements, and rejection of conflicting definitions. End-to-end tests still
verify actual archive contents and linkage. These
unit tests use the converter's
existing nlohmann/json dependency and do not add a test framework dependency.
The `cmake2spm` CLI and C++ unit tests link the same `cmake2spm_core` static
library. Individual features stay in separate C++ source files inside the core.
Configure-time input planning is separate from the conversion orchestration and tests
verify its target-local evidence and unchanged options when inference is unavailable.
Resource compatibility tests cover mapping restrictions, case-insensitive input and
module collisions, and supported target kinds independently of copying resource data.
Only the CLI is installed and exposed as a SwiftPM product.
Configure with `-DBUILD_TESTING=OFF` to build only the converter. The Python
integration tests still build actual generated packages with SwiftPM and run
separate consumers.

## Compatibility tests

The Core CI suite runs repository examples in two independent worker processes
(`tests/verify-examples.py --workers 2 --build-jobs 2 --check-snapshots`). Each
case keeps its own build directory and log; logs are replayed in case selection
order. The compiler job limit applies to CMake and SwiftPM. The default local
invocation remains serial. Snapshot comparison, checked-in package builds, and
artifact aggregation still run only after successful case verification. A failed
worker fails the suite and cannot produce a verified manifest artifact.

`sh verify.sh` exercises the bundled example. `python3 tests/verify-oss.py`
requires Python 3.12+ and tests pinned, SHA-256-checked upstream archives.
It creates a local Swift or C++ consumer, removes the entry-point CMakeLists.txt,
and builds and runs the consumer with SwiftPM in Debug and Release. The fmt fixtures exercise both an explicit ISO C++17 mode and conversion without specifying a C++ standard. The latter retains the actual configured compiler mode. The
fixtures are downloaded to temporary directories, not vendored.
The zlib fixture also commits the generated source package to a disposable
local Git repository and checks a clean consumer using a Git URL and exact
version. It verifies the resolved tag, manifest, module map, and headers, then
runs the consumer with CMake disabled. It does not publish a repository.

| Library | Version | Runtime check |
| --- | --- | --- |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | Parse a JSON array |
| [Google cpu_features](https://github.com/google/cpu_features) | 0.10.1 | Read host CPU info from Swift, rebuilding CMake object dependencies |
| [Google double-conversion](https://github.com/google/double-conversion) | 3.4.0 | Parse a decimal from C++ with upstream nested header paths and explicit Linux libm |
| [utf8proc](https://github.com/JuliaStrings/utf8proc) | 2.12.0 | Normalize decomposed Unicode to exact NFC UTF-8 bytes from Swift |
| [xxHash](https://github.com/Cyan4973/xxHash) | 0.8.3 | Verify the XXH32 empty-input hash from Swift and from the separately converted xxhsum executable |
| [LZ4](https://github.com/lz4/lz4) | 1.10.0 | Compress and decompress a byte array |
| [Brotli](https://github.com/google/brotli) | 1.1.0 | Decode a byte array using the generated decoder and its common library |
| [pugixml](https://github.com/zeux/pugixml) | 1.15 | Parse XML from Swift using C++ interoperability |
| [zlib-ng](https://github.com/zlib-ng/zlib-ng) | 2.3.3 | Compress and decompress from Swift in ISO C11 using portable fallbacks |
| [zlib](https://github.com/madler/zlib) | 1.3.1 | Compress and decompress from a staged package using generated zconf.h |
| [fmt](https://github.com/fmtlib/fmt) | 11.2.0 | Format values from a native C++ SwiftPM executable |
| [MD4C](https://github.com/mity/md4c) | 0.5.2 | Parse Markdown from Swift using a shared library, and run md2html with two static dependencies |
| [MaterialXCore](https://github.com/AcademySoftwareFoundation/MaterialX) | 1.39.6 | Create a node and verify a typed float from the generated C++ file-set package (Linux) |
| [miniz](https://github.com/richgel999/miniz) | 3.1.2 | Compress and decompress from Swift in normal and configure-generated amalgamated modes |
| [LibYAML](https://github.com/yaml/libyaml) | 0.2.5 | Parse YAML from Swift with GNU C99 and a private generated config header |
| [yaml-cpp](https://github.com/jbeder/yaml-cpp) | 0.9.0 | Parse YAML from C++ while preserving GNU C++11 |
| [libcbor](https://github.com/PJK/libcbor) | 0.14.0 | Read a CBOR integer from Swift with C17 and nested public headers |
| [json-c](https://github.com/json-c/json-c) | 0.19 | Resolve a JSON Pointer from Swift, with test-only files excluded and compiler macro preserved |
| [ZZIPlib](https://github.com/gdraheim/zziplib) | 0.13.80 | Read a deflated ZIP member from Swift using either system zlib or a tagged zlib source package |
| [libogg](https://github.com/xiph/ogg) | 1.3.6 | Round-trip bit fields from Swift with the configure-generated public header |
| [JsonCpp](https://github.com/open-source-parsers/jsoncpp) | 1.9.6 | Round-trip JSON from a C++ consumer while preserving ISO C++11 |
| [Jansson](https://github.com/akheron/jansson) | 2.14.1 | Read JSON from Swift using both private and public generated headers |
| [cmark](https://github.com/commonmark/cmark) | 0.31.1 | Parse Markdown from Swift with ISO C99 and exactly three public headers |

Verified locally on x86_64 Linux with CMake 4.5.1 and Swift 6.2.4.
GitHub Actions runs the compatibility suite on Ubuntu 24.04 and macOS 26 (Apple Silicon).

The pugixml fixture also generates two public C façades sharing a private C++
parser and pugixml. It runs separate Swift consumers for each SwiftPM product,
then runs a single Swift executable that imports both modules. Both checks run
in Debug and Release on the two CI hosts after removing the staged CMake files.

Additional pugixml fixtures check a shared PRIVATE C++17 dependency and a
C++20 graph where a PUBLIC dependency uses two levels of PRIVATE static
libraries. The generated packages are consumed by independent Swift and C++
clients in Debug and Release without CMake or the original include roots;
implementation-only headers must not become visible to the public consumer.
The synthetic C fixtures also cover shared and nested PRIVATE dependencies.
A separate pinned pugixml v1.15 fixture converts two C++17 products sharing
one parser target. Independent Swift and C++ consumers use both products in
Debug and Release after the original include directories are removed.
Synthetic C and ISO C++20 fixtures also select the shared PUBLIC dependency
as a third product; independent consumers exercise all three products, the
shared product alone, and one root alone in both build configurations.
A selected PRIVATE C source leaf is also tested in reference and generated
packages. Explicit and automatic selection are checked with separate Swift
and C consumers of a root alone, the private-leaf product alone and all
three products together in Debug and Release. Tests check that the original
implementation is compiled once, private includes are not exposed through
the root, and generated directory/module name collisions are rejected.
The equivalent C++17 and C++20 graphs also exercise a concrete C++ value and
out-of-line method in independent Swift and C++ consumers, with and without
the original headers. A C++17 pinned pugixml fixture also publishes a
privately linked parser as a separate product, preserving the native Linux
math link on its implementation target. Explicit and automatic selection
are checked with separate, combined, and root-only consumers. A nested
C++20 pinned pugixml graph exercises both selecting the intermediate private
decoder alone and automatic selection of the private decoder and parser
as separate products; independent Swift and C++ clients verify both
reference and actual generated packages without exposing the unselected
private APIs.
Automatic selection is also tested with a four-product C graph and a pinned
pugixml C++17 graph publishing the parser and both dependent products. Swift
and native-language consumers verify the generated packages in Debug and Release.

The nested FetchContent HTTPS fixture retries one confirmed transient HTTP
429, 502, 503, or 504 failure for a pinned repository archive when the source
and staging state are unchanged. The retry is bounded, preserves archive
checksums, and does not suppress failures. Controlled tests check the retry
conditions without making network requests. For a confirmed HTTP 503 with
a valid advertised expiry of at most five minutes, the retry waits for
that lifetime plus a short margin. It still fails on a second error,
does not change the archive identity or source tree, and leaves checksum
and TLS verification intact.

`python3 tests/verify-multiple-products.py` exercises both explicit selection
and automatic discovery. It checks that a common dependency occurs once,
compares preview and staged manifests, and builds a separate Swift client
plus the generated executable in Debug and Release without CMake.

### Combining source headers and XCFrameworks

`python3 tests/verify-sdk-source-composition.py` tests the public headers of
a local static dependency and two private INTERFACE dependencies in
separate Swift and C++ consumers. It also converts an explicit pair of
C products and an explicit pair of C++20 products that share one PUBLIC
target with an internal PRIVATE dependency. It compares the preview and staged
manifests, checks the module maps and header visibility, and imports both
products in independent Swift and C or C++ consumers in Debug and Release
after removing the original header directories and staged CMakeLists.txt.
Negative cases cover unsupported selection, incompatible C++ standards,
additional compile definitions and unproven include provenance. `python3 tests/verify-sdk-composition.py`
also checks two mapped static XCFrameworks built from synthetic C sources.
On macOS, it links and runs an independent Swift consumer in Debug and
Release. On Linux, the optional binary fixture needs `clang` and
`llvm-ar`; it checks conversion and manifest loading, not native linkage.

### Apple SDK and XCFramework slice checks

On Apple Silicon with Xcode, `python3 tests/verify-apple-slices.py` builds
C and C++ fixtures for macOS, iOS, and iOS Simulator. It compares the
evaluated CMake platform and compiler SDK paths with Xcode, then checks
that the selector rejects swapped device and Simulator archives even
though both are arm64. The Linux control uses `clang` and `llvm-ar`
cross-compilation to test the selector, not Xcode or SwiftPM linking.
These tests do not add iOS conversion to the CLI.

On macOS, `python3 tests/verify-xcframework-pack.py` exercises the
actual packaging CLI. Its SwiftPM client runs on macOS in Debug and
Release, and C clients link for iOS device and Simulator. The iOS clients
are not executed. The Linux control verifies input checks without Xcode.

## Repository layout

- [`src/cli/`](../src/cli/) — CLI entry point (the `cmake2spm` target).
- [`src/core/`](../src/core/) — conversion code and private headers in `src/core/include/` (the `cmake2spm_core` target).
- [`examples/`](../examples/) — runnable C, modular C++, and mixed SDK examples.
- [`tests/`](../tests/) — Python compatibility scripts and test fixtures. Root `verify.sh` remains the shell smoke-test entry point.

The [example guide](../examples/README.md) shows how to generate and build each
package. CI runs the same examples, not copies of their CMake projects. For the
multiple-product examples, CI compares every staged file for the default,
explicit narrow target path and explicit PUBLIC header export layouts.

## Source layout

`src/cli/main.cpp` handles CLI arguments. `src/core/cmake.cpp` runs configure and
reads the File API. `src/core/discovery.cpp` lists configured targets;
`src/core/conversion.cpp` validates and translates the target
graph. Installed header inference is split by responsibility:
`src/core/installed_headers.cpp` attributes the selected CMake archive and
file installers, `src/core/installed_source_layout.cpp` validates source-only
and nested source include paths, `src/core/header_dependency_closure.cpp`
proves flat local C header dependencies of an installed header list, `src/core/installed_configured_layout.cpp`
validates configure-time header copies and build include inputs,
`src/core/installed_directory_layout.cpp` verifies exact header-only
directory install rules with configured include roots,
`src/core/installed_trace_layout.cpp` verifies trace-backed private
configure inputs alongside installed public header groups, and
`src/core/installed_header_graph.cpp` attributes installed public headers
across linked source targets.
`src/core/public_header_fileset.cpp` validates explicit PUBLIC HEADERS file-set
member and include-root evidence independently of installation, including
multiple PUBLIC file sets and source-only PRIVATE sets.
`src/core/manifest.cpp` renders Package.swift, and `src/core/files.cpp` handles
staging, path checks and file creation.

The CLI and C++ unit tests link the same core library. The generated
self-host manifest keeps package-relative source and header paths and
exports only the CLI product. It explicitly excludes the repository's
examples, tests and docs from SwiftPM target scanning; the self-host
verification retains those directories in the build copy, including
localization fixtures, and checks the generated exclusions.


### Atomic staged publication

`python tests/verify-atomic-staging.py` runs a controlled configure barrier,
ordinary failure, SIGTERM/SIGKILL cancellation, existing destination
(including symlink), competing directory/file/symlink, and generated
temporary-path or escaping-symlink rejection tests.
Both core CI suites run this regression.
