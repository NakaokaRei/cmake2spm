# cmake2spm

**Experimental project.** cmake2spm generates a source-based `Package.swift` for
a supported C or C++ target in an existing CMake project. It reads the build
model that CMake resolves for one configuration, rather than translating
`CMakeLists.txt` line by line. Once the package is generated, SwiftPM compiles
the C or C++ sources without invoking CMake or using a prebuilt binary.

## When is it useful?

- **Use an existing C or C++ library from Swift.** Generate a SwiftPM package
  from an upstream project that ships CMake files but no `Package.swift`.
- **Add SwiftPM support without replacing CMake.** Use the generated manifest as
  a starting point for a SwiftPM build while keeping CMake for existing users.
- **Test whether a target can build from source with SwiftPM.** For supported
  targets, try a library or command-line tool locally without first creating
  an XCFramework or maintaining a separate hand-written manifest.

This is not a general CMake-to-SwiftPM migration tool. It does not automatically
map external packages such as those found by `find_package()`. Review the
generated manifest and test it on the platforms you intend to support. See
[the supported subset](#supported-subset) for details.

## Why build from source instead of shipping a binary?

With a source package, SwiftPM builds the C or C++ library as part of the
consumer's build. You don't have to prebuild and redistribute a binary for
every supported platform and architecture whenever the library changes.
Consumers can also step into the library's source while debugging or try a
local patch. cmake2spm saves the work of manually recreating supported CMake
settings in `Package.swift`; CMake is needed to generate the package, not to
build it afterward. Platform-specific settings still need to be reviewed and
tested on each intended destination.

A prebuilt binary can be a better choice when compiling the library is slow,
the source can't be distributed, or the original CMake build relies on
settings this converter cannot reproduce.

## Repository layout

- [`src/`](src/) — C++ converter.
- [`examples/`](examples/) — runnable C, modular C++, and mixed SDK examples.
- [`tests/`](tests/) — shared test data and example checks. Existing root
  `verify*.py` and `verify.sh` scripts run the broader compatibility checks.

The [example guide](examples/README.md) shows how to generate and build each
package. CI runs the same examples, not copies of their CMake projects.

## Quick start

Build the C++17 CLI with CMake 4.2+ on Linux or macOS. CMake downloads a
checksum-pinned nlohmann/json dependency when configuring the CLI. The converter
has no Python runtime dependency. Generate with CMake 4.2+ and a C toolchain;
build the generated package with Swift 5.9+. The CI matrix uses CMake 4.5.1
and the Swift toolchain installed on each runner.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/cmake2spm examples/01-c-adder/CAdder --list-targets
./build/cmake2spm examples/01-c-adder/CAdder CAdder --headers include
swift build --package-path examples/01-c-adder/CAdder
swift run --package-path examples/01-c-adder/Consumer Consumer
```

In this bundled example, the first argument is the CAdder project directory and the
second is the CMake target; they do not need to match. For example, the
[xxHash walkthrough](#build-a-cmake-command-line-executable-with-swiftpm)
uses the `xxHash` directory and the `xxhsum` target.

Pass `--cmake-source path` if CMake's source root is a subdirectory. Use
`--header path/to/public.h` (repeatable) for an explicit Clang module map, or
`--headers dir` for a conventional public include directory. Paths are
relative to the package root. Supply CMake cache values as `-DNAME=VALUE`.
The tool refuses to overwrite an existing package manifest.

## Compatibility tests

`sh verify.sh` exercises the bundled example. `python3 tests/verify-oss.py`
requires Python 3.12+ and tests pinned, SHA-256-checked upstream archives.
It creates a local Swift or C++ consumer, removes the entry-point CMakeLists.txt,
and builds and runs the consumer with SwiftPM in Debug and Release. The fmt fixture passes `-DCMAKE_CXX_STANDARD=17` explicitly so CMake reports the requested standard instead of relying on the host compiler's default. The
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


## Build cmake2spm itself with SwiftPM

Run `swift build` or `swift run cmake2spm --help` from the repository root.
SwiftPM builds the C++ tool without invoking CMake or downloading dependencies.
Using the compiled tool to **convert** a project still requires CMake.

The root `Package.swift` is generated from this project's CMake target, not
maintained by hand. To regenerate it with an already built executable:

```sh
out=$(mktemp)
./build/cmake2spm . cmake2spm --executable --print-manifest \
  --private-interfaces --auto-fetchcontent --stage-exclude build \
  --stage-exclude SwiftPMFetchContent --macos-minimum 10.15 > "$out" &&
  mv "$out" Package.swift
```

`--macos-minimum 10.15` records the macOS deployment minimum required by
`std::filesystem` in the SwiftPM manifest. The flag only changes the manifest;
it does not change the SDK or configure flags CMake uses.

CMake declares the pinned nlohmann/json dependency through FetchContent.
Regeneration resolves a fresh snapshot and translates its header-only include
requirement. The checked-in copy of the same single header lets SwiftPM
build without a download.

## Build a CMake command-line executable with SwiftPM

For an xxHash v0.8.3 checkout named `xxHash`:

```sh
./build/cmake2spm xxHash xxhsum --executable --cmake-source cmake_unofficial \
  --stage-dir xxhash-swiftpm -DBUILD_SHARED_LIBS=OFF -DXXHASH_BUILD_XXHSUM=ON \
  -DCMAKE_BUILD_TYPE=SwiftPM
printf '' | swift run --package-path xxhash-swiftpm -c release xxhsum -H0 -
# 02cc5d05  stdin
```

`--executable` replaces the public header options. It supports a selected
standalone C/C++ executable or a linear chain of up to two in-tree static
libraries. The ordered archive paths must match the configured link command.
The tool and its libraries are built from sources. Use Unix Makefiles or
Ninja; the linker language must match the executable source language.
Internal dependency names may use hyphens, mapped to underscores unless
the result collides. Extra CMake linker flags, system or external link inputs,
branching graphs, and install layouts are not converted.
SwiftPM uses the selected target name (or explicit `--module-name`) for its
executable, not a CMake output-name override.

## Find a CMake target name

```sh
./build/cmake2spm examples/01-c-adder/CAdder --list-targets
# CAdder    STATIC_LIBRARY
```

Discovery lists the targets returned by the configured CMake File API as
tab-separated name and type, sorted by name. Use a `STATIC_LIBRARY` name, a standalone `SHARED_LIBRARY` name, or an `EXECUTABLE` name with `--executable` as the second
argument of the conversion command. Listing a target does not
guarantee its flags or dependencies can be translated. CMake aliases and
imported names are not necessarily present in the listing.

Use `--cmake-source DIR` and the same `-DNAME=VALUE` options as for conversion
to select the intended configuration. Discovery does not need public-header
options or create a `Package.swift`. It configures a disposable copy using
the staged-mode regular-files-only rules, so ordinary configure writes
do not alter your checkout. **This is not a sandbox:** use only trusted
CMake projects.

## Detect a public include directory

With CMake 4.5+ (File API codemodel v2.12), replace the explicit header options
with `--auto-headers`:

```sh
./build/cmake2spm examples/01-c-adder/CAdder CAdder --auto-headers
```

This uses the selected library's public include metadata, not its private
compiler search paths. It requires exactly one existing directory below the
package root and rejects system, language-specific, build-tree, external,
and symlinked paths. If there is no unique supported directory, use an
explicit header option instead. Explicit options still work with CMake 4.2+.

## Preview the manifest

```sh
./build/cmake2spm examples/01-c-adder/CAdder CAdder --headers include --print-manifest
```

This runs conversion checks in a disposable copy and writes the prospective
`Package.swift` to stdout, leaving an existing manifest and source checkout
alone. CMake diagnostics go to stderr. It does not build the package or persist
the generated headers and sources, so use normal conversion to produce a
buildable package. Options such as `--generated-header` and `--generated-source`
also work for previews because the copy is already staged. Do not pass
`--stage-dir` with preview, and run it only on trusted CMake projects. If you
redirect stdout, choose a separate file: the shell truncates the destination
before the tool starts.

## Select a CMake configuration

Single-configuration generators work as before. If the CMake File API
reports multiple configurations, choose one by exact name instead of
letting the converter guess:

```sh
CMAKE_GENERATOR="Ninja Multi-Config" ./build/cmake2spm examples/01-c-adder/CAdder --list-targets --configuration Debug
CMAKE_GENERATOR="Ninja Multi-Config" ./build/cmake2spm examples/01-c-adder/CAdder CAdder --headers include \
  --configuration Debug --omit-flag=-g
```

This selects one CMake snapshot for both the target inventory and the
generated package. It does not generate separate SwiftPM Debug and Release
settings. The example explicitly leaves debug-symbol flags to SwiftPM;
other unsupported flags still need review. The multi-config tests use
Ninja, which must be installed for these commands.

## Supported subset

The converter uses one evaluated CMake configuration and supports a single
static library product with its in-tree static link dependencies, or a
standalone shared library on macOS and Linux. SwiftPM builds the latter as
a `.dynamic` product, with SwiftPM's naming and install metadata (not CMake's
`OUTPUT_NAME` or versioned soname). Custom link flags and explicit dependencies
of shared libraries are rejected. Each target
must have one homogeneous C or C++ compile group, checked-in sources (or
explicitly staged configure-generated C sources), in-tree includes and simple
definitions. Static libraries may embed leaf CMake object libraries through
`$<TARGET_OBJECTS:...>`. Only object files matching the exact declared
CMake artifacts are translated, as internal SwiftPM targets rebuilt from source.
Direct object-library products and prebuilt object files are not supported.
Simple attached compiler options such as `-DNAME=VALUE` are kept
as SwiftPM definitions too; conflicting macro definitions are rejected. System library links for `m` and, on Linux, `dl` are supported. Build-time
generated sources, build-only dependencies, and overlapping source files are not supported.
External targets require an [explicit package mapping](#map-an-imported-cmake-target-to-a-swiftpm-product) or the [system zlib opt-in](#link-the-destination-toolchains-zlib). Opt-in staged packages can include selected
configure-time generated headers. Dependent targets are internal to the package: only the selected
product is exported, and public headers must not require separate dependency
module imports. It is not
a translation of arbitrary CMake semantics. Unmapped flags and dependencies
fail closed where reported by the File API. Fixture-level exceptions explicitly
acknowledge omitted flags: cJSON's `-fvisibility=hidden` and LZ4's and Brotli's `-fPIC`.
xxHash and Brotli configure a custom `SwiftPM` configuration to avoid importing CMake's
Release-only optimization flags. Passing tests does not prove ABI or build-flag
parity with the original CMake build. Run it only on CMake projects you trust,
because configure executes project code.

For C targets, ISO C90, C99, C11 and C17 map to `.c90`, `.c99`, `.c11` and `.c17`;
explicit GNU modes map to `.gnu90`, `.gnu99`, `.gnu11` and `.gnu17`. Equivalent C90 spellings such as
`-std=gnu89` are normalized. SwiftPM uses one C mode for the entire package:
mixing dialects, standards, or explicit and implicit modes is rejected.

For C++ targets, the CMake File API must report a supported standard (11,
14, 17 or 20); explicit GNU dialect flags map to SwiftPM's matching mode (for
example, `-std=gnu++11` maps to `.gnucxx11`). All C++ targets must agree on
both the standard and dialect. A Swift client importing a C++ API
must enable `.interoperabilityMode(.Cxx)` itself. `--module-name` overrides
invalid Swift module names such as `pugixml-static`. `--link-library m@linux`
records the Linux math-library requirement for pugixml explicitly; the
converter does not infer implicit compiler link choices.

## Private header-only CMake dependencies

To convert a static library with an implementation-only, same-project
header-only CMake dependency, opt in with `--private-interfaces`:

```sh
cmake2spm path/to/project Library --headers include --private-interfaces
```

The converter accepts a direct `PRIVATE` link and follows supported
`INTERFACE_LIBRARY` edges within the project. SwiftPM builds the original
sources with their evaluated header search paths and definitions; the
interface-only libraries do not become additional SwiftPM targets. Keep these
dependencies out of the library's public headers.

A private header-only link can coexist with separately validated FetchContent
dependencies, including an XCFramework mapping in automatic FetchContent mode.
The INTERFACE target itself must still be proven header-only: it cannot forward
a compiled library, custom interface sources or linker options. This mode does
not handle PUBLIC header dependencies, regular SwiftPM product mappings, or a
project-supplied `CMAKE_PROJECT_TOP_LEVEL_INCLUDES` override. The temporary
inspection hook runs only during conversion.

## Public header-only CMake dependencies

Use `--public-interface-headers` (CMake 4.5+) when a local static C
library exposes types from local header-only CMake targets linked `PUBLIC`.
Direct and transitive header-only links are supported, including shared dependencies:

```sh
cmake2spm path/to/project PublicProbe --public-interface-headers \
  --stage-dir /tmp/PublicProbePackage \
  --export-header include/probe.h \
  --export-header types/vendor/types.h=vendor/types.h
```

Each reachable CMake target must publish one distinct in-project include root.
List every `.h` file from those roots explicitly with its original path relative
to its include root. Export a shared dependency’s headers just once. For example, Swift can follow `#include <vendor/types.h>`
from `probe.h` because the staged public include directory preserves
`vendor/types.h`. No other target or consumer include flags are required.
The original project is not changed.

The same staging mode also supports a single ISO C++17 static library with
explicit `.h` and `.hpp` exports. For example, export both `include/sdk.hpp`
and `types/vendor/types.hpp=vendor/types.hpp` when `sdk.hpp` includes
`<vendor/types.hpp>`. A separate Swift consumer enables
`.interoperabilityMode(.Cxx)` and selects C++17 for the imported headers.
This does not translate public compile definitions or arbitrary C++ APIs
that the Swift compiler cannot import.

This mode rejects incomplete exports, ambiguous header paths, symlinks, public
compiler flags and definitions, extra include roots, compiled or imported
dependencies, and generated inputs. Use the separate `--private-interfaces` mode for implementation-only
header dependencies.

## Map an imported CMake target to a SwiftPM product

With CMake 4.5+, `--package-map FILE` can replace one directly linked
imported library of the selected static target with a SwiftPM
product. For example, save this as `packages.json`:

```json
{
  "Foo::Foo": {
    "url": "https://example.com/acme/foo-source.git",
    "version": "1.2.3",
    "product": "CFoo"
  }
}
```

```sh
./build/cmake2spm MyProject MyLibrary --headers include --package-map packages.json
```

The URL is the Git repository, the version is an exact release tag, and the
product is the library product that repository exports. The converter emits
both the package dependency and the target's product dependency. CMake still
needs to find the original dependency while configuring; after conversion,
SwiftPM resolves the mapped package instead. The mapped product must expose
compatible headers and symbols. The converter replaces only include paths
attributed to that exact import and rejects unsupported transitive links or
unrelated external paths.

Use a simple HTTPS URL for distributable manifests. Absolute `file://` Git URLs
can be used for local tests, but are not portable. The converter does not fetch
or verify the SwiftPM repository during generation, or infer SwiftPM names or versions from CMake imports.

For a real example, the Swift cmark 0.7.1 fixture maps the CMake imported
target `libcmark-gfm` to product `cmark-gfm` from
`https://github.com/swiftlang/swift-cmark.git`. The test configures against a
temporary CMake install, deletes that install, then checks that a separate
Swift consumer can fetch the exact tag over HTTPS and render Markdown.

### Map local XCFramework binaries (Apple platforms)

With CMake 4.5+ at conversion time, use `--package-map FILE` for named,
directly linked CMake imported libraries, including links inside a converted
in-tree dependency. SwiftPM consumers do not need CMake:

```json
{
  "Example::Math": { "binaryTarget": { "path": "Vendor/Math.xcframework" } }
}
```

The XCFramework and the archive used by CMake must be inside the input package.
CMake can link the slice declared by `Info.plist` directly, or link a separate
`.a` file whose contents match that slice byte-for-byte. The converter checks the
slice for the selected macOS architecture. This mode supports a single macOS architecture,
not iOS, simulator or custom toolchain configurations. To inspect a generated
manifest on Linux, use a JSON-capable `plutil` and specify
`-DCMAKE_OSX_ARCHITECTURES=arm64` or `x86_64`. The bundle name must match its SwiftPM module name.
If the import publishes headers, they must be the slice's `Headers` directory
and provide the appropriate module map. The converter emits one local binary
target per mapping and preserves the direct link on the consuming source target.
No absolute library or header paths are emitted. Use `--stage-dir` to produce
a standalone package copy. This mode does not turn a bare `.a` into an XCFramework.

To emit a remote binary target, add `url` (an HTTPS ZIP URL), `checksum`
(the ZIP's SHA256), and `verificationZip` (a local copy of that ZIP, relative
to the mapping file or absolute). Keep `path` as the local XCFramework
used to verify the archive CMake links. During conversion, Python 3 checks the ZIP checksum and verifies
that every regular file matches that local XCFramework without extracting
the archive. Only the URL and checksum appear in the manifest. Conversion
does not download or publish the binary, and the staging copy retains the
original local inputs. SwiftPM downloads the ZIP when the package is built.

If CMake uses `find_library` and links the resulting static archive path
instead of a named imported target, map that exact link input explicitly:

```json
{
  "file:Prebuilt/libMath.a": { "binaryTarget": { "path": "Vendor/Math.xcframework" } }
}
```

Use a project-relative or canonical absolute archive path. The converter
compares the raw archive byte-for-byte with the selected XCFramework slice.
It does not wrap a bare archive or silently substitute a different binary.
If CMake explicitly adds that slice's `Headers` directory, the generated
binary target supplies it instead. This does not map other external header
directories. Absolute paths are only used for matching, never emitted.

Internal library names normalize hyphens to underscores. Distinct CMake targets
that normalize to the same SwiftPM name still fail.

## Bundle a pinned FetchContent source dependency

For a narrow class of CMake projects, the person converting the library
does not need to know the FetchContent name or prepare a source directory:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage --auto-fetchcontent
swift build --package-path MyPackage
```

This experimental mode follows the static-library link graph without a fixed
dependency-count limit. Each distinct FetchContent request must have an HTTPS
archive and a SHA256 hash, or a supported commit-pinned HTTPS Git declaration.
CMake acquires these sources during configure. The converter stages them under
`SwiftPMFetchContent/` and verifies that exactly one ordinary static target per
fetched dependency is reachable from the selected library through direct CMake
links. The selected library may reach a fetched dependency through ordinary
static libraries in the same project; fetched code cannot link back into the
project. A shared dependency is staged and emitted
once; compile-only and build-order-only relationships cannot establish a link.
SwiftPM then builds the staged sources without CMake, a separate dependency
manifest, or another download. Different projects may need their own CMake options.

An executable can also use this mode with `--executable --private-interfaces`
when it directly links exactly one proven header-only INTERFACE target from
one fetched source. The include directory becomes a compiler search path,
not a separately compiled SwiftPM target. Compiled link dependencies in this
executable mode are rejected. See [cmake2spm's own manifest
regeneration](#build-cmake2spm-itself-with-swiftpm) for a working example.

A fetched library can use another fetched library's public source headers
when CMake 4.5 or newer identifies the include directory as part of that direct
link. For example, a fetched XML adapter can include `<pugixml.hpp>` from
pugixml without any manually configured SwiftPM include paths.

Use this mode only on trusted projects: CMake runs project code during configure;
the provider is not a sandbox. Cycles, custom providers, unpinned Git downloads, custom
download options, private cross-archive include overrides, and other unsupported
CMake features still fail rather than being silently translated.

### Fetch a Git dependency at a fixed commit

Automatic staging also supports an HTTPS Git repository URL ending in `.git`,
a full 40-digit commit ID in `GIT_TAG`, and an explicit empty `GIT_SUBMODULES`
list. Use modern CMake policies and no custom Git/download commands, shallow
checkout, or submodules. The Git executable must be available when converting.
For example, a project may declare:

```cmake
FetchContent_Declare(json_vendor
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG c859b25da02955fef659d658b8f324b5cde87be3
    GIT_SUBMODULES ""
)
```

CMake performs acquisition. The converter rejects references that aren't
commit IDs and checks the checkout's origin, revision, and unchanged tree
before copying sources without Git metadata. SwiftPM does not clone the
repository or run CMake when it builds the staged package.

### Combine fetched source with a mapped XCFramework

A staged package can use an automatically fetched source library alongside
an explicitly mapped XCFramework. Use `--auto-fetchcontent --package-map map.json`
with `--stage-dir` (or `--print-manifest` to preview). The map must contain
only `binaryTarget` entries in this mode. The equivalent manual source
staging mode `--fetchcontent-source` also accepts binary-only mappings.

CMake still acquires the source dependency. SwiftPM receives a source target
and a separate binary target. Binary maps must still name an existing
XCFramework whose archive matches CMake's link input. This does not support
unmapped binaries or fetched sources that link back into project-owned libraries.

For a SHA256-pinned HTTPS archive or commit-pinned HTTPS Git checkout that only
ships binaries (no root `CMakeLists.txt`), CMake can fetch it and link the archive
via `find_library`. The normal Git pinning and checkout verification rules still apply.
Add a `file:SwiftPMFetchContent/<lowercase-name>/<archive-path>` entry in
`--package-map` pointing to an existing XCFramework. The converter verifies
the direct link and matches the linked archive byte-for-byte to the selected
XCFramework slice. SwiftPM links the XCFramework as a `.binaryTarget`; the
fetched archive does not create a source target. This does not turn an
arbitrary archive into an XCFramework. Manually staged binary payloads can
use their actual project-relative path as the `file:` key.

### Use a previously generated header from the source tree

If a library declares `add_dependencies(MyLibrary generate-definitions)` only
to refresh a header during CMake builds, generate that header once with your
normal project workflow and then opt in:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage \
  --prebuilt-header generate-definitions=include/my_sdk/definitions.h
```

The header must already exist in the project and be under an evaluated include
directory of the consumer. The converter does not run the utility; it keeps the
already-present header in the staged source tree and omits only the proven,
direct, order-only dependency on the named utility. Repeat the option for each
header you rely on, and regenerate and reconvert when its inputs change. Do
not use this option for a utility that also generates sources, sets required
build state, or produces other inputs you have not prepared. An undeclared
utility or unsupported link still fails.

### Include a header generated by one dependency

With either FetchContent source mode, use `--fetch-generated-header NAME` to
include an explicitly named header from the verified build directory of the
single fetched static library. For example, a wrapper directly linking zlib
v1.3.1 can use `--auto-fetchcontent --fetch-generated-header zconf.h`.
Provide basenames, not paths, and list all headers in the dependency's
build-directory root.
The file must already exist after CMake configure; build-time generators,
generated sources, and staging generated headers across a transitive graph
are not supported.
The converter preserves the header search entry on the library and any
direct consumer where CMake attributes that include to the dependency link.
It does not automatically export the generated header through the wrapper's
public Swift module or guess which headers to select.

### Use an existing snapshot instead

If the dependency does not have a Swift package, the experimental
`--fetchcontent-source NAME=DIR` mode converts one locally supplied
FetchContent static source dependency into an internal target of the same
SwiftPM package as its parent:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage \
  --fetchcontent-source my_dependency=vendor/my_dependency
```

`NAME` is the content name from `FetchContent_Declare`; `DIR` is a directory
under the original package root. Place the pinned source snapshot there first
and verify its version or checksum. During conversion, the tool passes the
staged directory to CMake as its local FetchContent override and requests
disconnected population. It does **not** download, resolve, or verify the
snapshot against the declaration. It validates that the selected static
library directly links one leaf static target whose source and standard
FetchContent build directory match the override. The two targets' source
files must remain separate. No dependency `Package.swift` or second package
repository is needed. Other FetchContent graphs are outside this mode's scope.

The cJSON and pugixml fixtures verify C and C++ source dependencies,
respectively, by running separate Swift consumers in Debug and Release after
removing both CMake entry points. A proven private FetchContent target can
replace hyphens with underscores (for example, `pugixml-static` becomes
`pugixml_static`); colliding target names are rejected. The selected public
product name is not changed. The pugixml fixture uses C++ interoperability
when importing its C++ declarations. A second Swift consumer calls only the
same package's C-compatible facade without enabling C++ interoperability.
The converter does not generate that facade; the CMake project defines
the public header and C linkage. The mixed C/C++ fixture stages and builds both
cJSON and pugixml together without dependency-specific command-line inputs.

## Link the destination toolchain's zlib

If the selected static library links the imported `ZLIB::ZLIB` target supplied by
CMake's `FindZLIB` module, explicitly opt in with `--system-zlib`:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --system-zlib
```

The generated manifest links `z` and expects `zlib.h` and the library in the
destination compiler's ordinary search paths (for example, the macOS SDK or
the Linux zlib development package). SwiftPM builds the converted target from
source, not zlib. It does not copy the library chosen by CMake or turn custom
zlib locations into portable paths. This is not a general importer: other
external targets, transitive imported libraries and external include paths
remain unsupported.

## Staged packages with generated headers

For an upstream project that generates a header at CMake configure time or
rewrites files in its own checkout during configure, use a new sibling output
directory:

```sh
./build/cmake2spm /path/to/zlib-source zlibstatic \
  --stage-dir /path/to/zlib-swiftpm --header zlib.h --generated-header zconf.h \
  -DZLIB_BUILD_EXAMPLES=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
swift build --package-path /path/to/zlib-swiftpm
```

Staged mode copies the source tree (excluding Git and SwiftPM metadata) before
running CMake. It requires regular files and directories and an output
directory that does not already exist. For a nested CMakeLists.txt, pass
`--cmake-source DIR` relative to the original project root; the same
subdirectory is configured inside the copy, not in the original checkout. Each explicitly selected
header is copied from the configure output to the same relative path in the
staged package, where it can replace the checkout's fallback header. Unlisted
generated inputs are rejected. Configure-time outputs are host-specific;
generate separately for each target environment. Staged mode protects the
checkout from ordinary project configure writes, but does not sandbox CMake.

Use repeatable `--stage-exclude DIR` to omit an existing, project-relative
directory from the disposable discovery or staged conversion copy. This is
useful when disabled test or documentation folders contain symlinks or large
assets. Excluded directories must not be required for the configured build;
choose the matching CMake options (for example, turn off tests). Files outside
excluded directories still follow the regular-files-only staging rules.

Use repeatable `--generated-source BUILD_C_FILE` with `--stage-dir` for
a `.c` file already present immediately after CMake configure. Paths are
relative to the configure output and copied to the same relative path in
the staged package. Each selected file must be compiled by the chosen
target graph; it cannot replace a checked-in file or follow a symlink.
This does not run any build-time generators or custom commands. For miniz
with `-DAMALGAMATE_SOURCES=ON`, stage `amalgamation/miniz.c` with this option
and `amalgamation/miniz.h` with `--generated-header`, then export the header.

When a public header uses a quoted include and expects a generated header beside
it, specify an additional staged copy with `--generated-header BUILD_PATH=ALIAS`.
For Jansson, use `--header src/jansson.h`,
`--generated-header include/jansson_config.h=src/jansson_config.h`, and
`--generated-header private_include/jansson_private_config.h`. The original
build-relative paths are still mirrored for the C compiler; the alias lets the
Swift consumer import the public header without extra search flags. Aliases
cannot overwrite an existing staged file.

Use `--export-header FILE` (repeatable, staged mode only) when public headers
need a dedicated include directory. It replaces `--header` or `--headers`.
Paths are relative to the staged checkout and can select both source and
explicitly staged generated headers. Files are copied by basename by default into
`SwiftPMHeaders/<module>`; destination paths must be unique. List every needed public
header and companion. To retain a nested include layout, use
`--export-header SOURCE=DEST` with a destination relative to the public include
directory (e.g. `src/cbor/maps.h=cbor/maps.h`). Filter out internal headers;
if using nested directories, choose a module name different from a top-level
umbrella header basename so SwiftPM can infer the umbrella directory.
For cmark, export `src/cmark.h`, `src/cmark_export.h`, and `src/cmark_version.h`,
and keep the two existing `--generated-header` options for the generated files.
Private headers stay in `src`.

## Source layout

`src/main.cpp` handles CLI arguments. `src/cmake.cpp` runs configure and
reads the File API. `src/discovery.cpp` lists configured targets;
`src/conversion.cpp` validates and translates the target
graph. `src/manifest.cpp` renders Package.swift, and `src/files.cpp` handles
staging, path checks and file creation.

## Bundle explicitly selected runtime resources

For a local static library and its in-project static dependencies,
repeat `--resource FILE` in staged mode to
bundle existing data files and retain their project-relative locations:

```sh
cmake2spm input Example --headers include --stage-dir /tmp/ExamplePackage \
  --resource assets/defaults.json --resource assets/rules/table.csv
```

The generated manifest adds an `ExampleResources` Swift library product,
separate from the original C/C++ product. Add both products to the
consumer, import `ExampleResources`, and use
`ExampleResources.Resources.directory` to locate the `Data` directory:

```swift
import ExampleResources

let url = ExampleResources.Resources.directory?
    .appendingPathComponent("assets/defaults.json")
```

Pass the resulting absolute path to a library API that accepts it. The
C/C++ library's resource lookup is not rewritten. The converter copies
only named, existing data files. Installation trees and test fixtures
are not auto-imported, and files created by CMake are not supported. Shader compilation, Qt resource embedding,
and build-time generated data are outside this mode.
