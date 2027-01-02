# Convert CMake targets

[Documentation index](README.md)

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

## Generate multiple products

```sh
cmake2spm ./sdk Reader Writer --stage-dir ./SDKSelected
cmake2spm ./sdk --stage-dir ./SDKAll
```

Each selected CMake target becomes one SwiftPM product. Shared dependencies
appear once in `targets`; a dependency becomes a product only if selected.
The package name comes from CMake's top-level `project()`. Order of the input
names does not change the manifest.

With no names, the converter selects project-owned static libraries,
standalone shared libraries and executables from the configured CMake graph.
It does not expose custom, imported, interface or object targets as products.
An unsupported dependency of a selected target is an error, not something the
converter silently drops. Disable targets you do not need with the project's
own CMake options, or select an explicit subset.

This mode uses CMake 4.5+, infers a single checked-in public include directory
per library when present, and does not accept target-specific flags such as
`--headers`, `--package-map` or `--resource`. Libraries with no public
include directory expose an empty Clang module. Shared libraries must be
standalone. Executable links must meet the same static-chain restrictions as
single-target conversion. SwiftPM cannot assign one compiled source to several
targets in this layout or specify conflicting C/C++ dialects at the package
level. Select a subset when the CMake project builds several variants from
the same source files.

For eligible staged multiple-product graphs with proven PUBLIC or PRIVATE local static
source links, the converter selects the narrow target paths and scoped
public/private header layout automatically. Other graphs retain their existing
layout. To explicitly request the narrow layout, use `--narrow-target-path`
with inferred public header directories; `--export-dependency-headers` remains
supported. In-place conversion does not infer the narrow layout. For a graph connected only by PRIVATE links, the default staged or preview conversion scopes implementation headers and creates separate products only when selected. The explicit narrow and PUBLIC-export options retain their previous behavior. See
[the supported PUBLIC dependency graphs](headers.md#narrow-target-paths-with-public-static-dependencies)
for the additional constraints. A dependency reached through verified PUBLIC
links may also be selected as its own product; it appears once in `targets`.
Omit target names to discover all eligible project-owned static library
products, including shared PUBLIC dependencies and independent libraries.
A selected C or C++ library reached exclusively through PRIVATE links can also be
published separately if its outgoing source-library links are all proven
PRIVATE. Nested implementation dependencies remain private unless
independently selected. No other link libraries are allowed, except the
already translated native math link (`m`) on a C++ implementation.
Its implementation is compiled once in a private target; a separate public
target exposes its headers only to consumers that select that product.
This opt-in mode still rejects executables, shared libraries, PRIVATE targets with PUBLIC outgoing links and mixed C/C++ graphs rather than silently omitting them.
Use C throughout the graph, or one explicit ISO C++17 or C++20 standard throughout.

### Static library linking semantics

A CMake static library is normally linked as an archive: the linker can extract
only the archive members needed to resolve references. When SwiftPM builds a
library from source, its build system can combine translation units or pass
object files directly to the consumer's link. A SwiftPM library product declared
with `type: .static` does not, by itself, guarantee the same archive-member
extraction semantics.

This distinction is observable when a library contains an otherwise unreferenced
translation unit with a static initializer, or a strong definition that overrides
a weak definition in another translation unit. The native CMake consumer and the
SwiftPM source consumer can link successfully but return different results.
The [Linux differential examples](../examples/91-static-archive-extraction-caveat/README.md) demonstrate
this with independent C/C++ and Swift consumers on x86_64 GNU/Linux.

If the program relies on selective archive-member extraction, use the original
CMake-built library as a binary dependency rather than assuming the generated
source targets preserve its behavior. On supported Linux configurations, the
artifact bundle command preserves the original archive bytes; the examples
verify this mitigation on native Linux. For other destinations, verify the
native archive and consumer independently. This is distinct from CMake
`WHOLE_ARCHIVE`, which deliberately selects all archive members. The converter
does not infer these semantics from source code or promise general link-time
equivalence.

### Cyclic static-library dependencies

CMake can link a cycle among static libraries by letting the linker search
archives in an appropriate order. SwiftPM target dependencies cannot express
that cycle directly. cmake2spm rejects it and prints the CMake target names,
for example `Cycle in linked CMake targets: Alpha -> Beta -> Alpha`. It does
not create a partial staged package.

Merging the sources into one target is not a general fix. An archive link
may leave an unused object file out; linking the same files directly can
include that object and report a duplicate symbol. A hand-written one-target
SwiftPM package works for the simple fixture in our tests, but cmake2spm
does not perform this transformation. To convert from source, break the
cycle in CMake (for example, move shared code into a lower-level library)
and rerun the original CMake tests before converting.

See [CMake's static-library cycle rules](https://cmake.org/cmake/help/latest/command/target_link_libraries.html#cyclic-dependencies-of-static-libraries).

## Staged package publication

`--stage-dir NEW_DIR` prepares the package in a private temporary directory
on the destination filesystem. The requested directory is published only
after all conversion checks succeed, using an atomic no-replace rename on
macOS or Linux. If another process creates the requested path during
conversion, cmake2spm fails without replacing it. An interrupted conversion
may leave an unpublished temporary directory, but not an incomplete
package at the requested path.

Staged CMake configuration runs in that disposable checkout, not in the
final directory. If a configure script writes a file containing the
temporary staging path, cmake2spm rejects the result rather than publish a
dangling reference. Generated absolute, escaping, or dangling symlinks and
special files also prevent publication. Use portable, relative paths for
generated package inputs. As with discovery and previews, this is not a sandbox for
untrusted CMake scripts.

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
  --configuration Debug --omit-flag=-g --print-manifest
```

This selects one CMake snapshot for both the target inventory and the
generated package. It does not generate separate SwiftPM Debug and Release
settings. The example explicitly leaves debug-symbol flags to SwiftPM;
other unsupported flags still need review. If you want SwiftPM to choose its
own warning, optimization and debug-information settings, use
`--omit-standard-flags` to omit the supported subset, for example `-Wall`,
`-Wextra`, `-Werror`, `-O3`, and `-g`. The converter reports what it omits;
floating-point options (including `-Ofast`), visibility, PIC flags, and
arguments forwarded to other tools are not covered. The exact diagnostic-only
flags used by [libdeflate](../examples/60-libdeflate-diagnostics/README.md) include
`-Wimplicit-fallthrough`, `-Wmissing-field-initializers`,
`-Wmissing-prototypes`, `-Wundef`, and `-Wvla`. Other explicitly supported
diagnostics include the GCC warning and diagnostic-display flags in the
[c-ares example](../examples/61-cares-diagnostics/README.md), plus
`-Wno-format-extra-args` and `-Wno-array-bounds` from
[libxml2](../examples/67-libxml2-namespaced-headers/README.md), not arbitrary
`-W*` options. Without the option,
conversion still requires explicit handling of each unsupported flag.
The multi-config tests use
Ninja, which must be installed for these commands.

### Preserve selected compiler flags for local use

The repeatable `--preserve-compiler-flag=FLAG` option retains exactly
`-fno-strict-aliasing` or `-fvisibility=hidden` from the evaluated compile
command as SwiftPM `.unsafeFlags`. It requires an explicitly selected
standalone static C or C++ source target with a single compile group, staged
or preview conversion, and no external package or binary mappings. It does
not insert flags that CMake did not use, translate unknown flags, or
silently omit conflicting flags.

**This is for local package dependencies only.** SwiftPM accepts a local
path dependency containing unsafe flags, but rejects a versioned dependency
product containing them. Do not use this option to produce a distributable
versioned package. See [local compiler flags](../examples/56a-local-compiler-flags/README.md).

## How source files and language modes are selected

The converter reads CMake's evaluated compile groups for the selected target,
rather than scanning all files in a directory. For example, both
`target_sources(sdk PRIVATE src/decoder.cpp)` and a CMake glob can add a
source to a target. The generated SwiftPM `sources:` list names each
resolved source explicitly so unrelated files are not picked up.

CMake's `CXX_STANDARD 17` with `CXX_EXTENSIONS OFF` becomes SwiftPM
`cxxLanguageStandard: .cxx17`. This is a language standard, not a compiler
version or a Debug/Release setting. When CMake selects the GNU C++17 dialect
(`-std=gnu++17`), the corresponding SwiftPM mode is `.gnucxx17`.
When CMake omits an explicit `-std=` flag because the configured
compiler already meets the requested standard or features, the converter
can preserve the compiler's reported default C++11, 14, 17,
or 20 mode and its ISO/GNU extension setting. It checks that the compiler
identification report agrees with the CMake File API toolchain, rather
than assuming a mode. An unsupported or ambiguous compiler default is
rejected. This is the evaluated destination's mode, so different
compilers can produce different manifests.

## Supported subset

In single-target mode the converter uses one evaluated CMake configuration
and supports one static library product with its in-tree static link dependencies, or a
standalone shared library on macOS and Linux. SwiftPM builds the latter as
a `.dynamic` product, with SwiftPM's naming and install metadata (not CMake's
`OUTPUT_NAME` or versioned soname). Custom link flags and explicit dependencies
of shared libraries are rejected. Each target
normally has one homogeneous C or C++ compile group, checked-in sources (or
explicitly staged configure-generated C/C++ sources), in-tree includes and simple
definitions. A standalone local static library with `--headers` can also
contain one C and one C++ compile group with matching definitions and include
paths. SwiftPM keeps the two language standards but applies target settings
to both source languages, so different per-language settings are rejected.
Static libraries may embed leaf CMake object libraries through
`$<TARGET_OBJECTS:...>`. Only object files matching the exact declared
CMake artifacts are translated, as internal SwiftPM targets rebuilt from source.
Direct object-library products and prebuilt object files are not supported.
Simple attached compiler options such as `-DNAME=VALUE` are kept
as SwiftPM definitions too; conflicting macro definitions are rejected. System library links for `m` and, on Linux, `dl` are supported. Build-time
generated sources, build-only dependencies, and overlapping source files are not supported.
External targets require an [explicit package mapping](dependencies.md#map-an-imported-cmake-target-to-a-swiftpm-product) or the [system zlib opt-in](dependencies.md#link-the-destination-toolchains-zlib). Opt-in staged packages can include selected
configure-time generated headers. Dependent targets are internal to the package: only the selected
product is exported. Public headers must not require separate dependency module
imports unless the graph is covered by the opt-in
[public source header staging mode](headers.md#narrow-target-paths-with-public-static-dependencies),
which preserves proven PUBLIC links and scoped PRIVATE headers. It is not
a translation of arbitrary CMake semantics. Unmapped flags and dependencies
fail closed where reported by the File API. Fixture-level exceptions explicitly
acknowledge omitted flags: cJSON's `-fvisibility=hidden` and LZ4's and Brotli's `-fPIC`.
xxHash and Brotli configure a custom `SwiftPM` configuration to avoid importing CMake's
Release-only optimization flags. Passing tests does not prove ABI or build-flag
parity with the original CMake build. Run it only on CMake projects you trust,
because configure executes project code.

If an in-tree include path is missing or points to a file instead of a
directory, the error identifies the converted target and the relative path.
For a compile definition whose value cannot be translated, the error names
the target and macro without printing its value. Neither case is silently ignored.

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
records the Linux math-library requirement for pugixml explicitly.
Alternatively, the experimental `--preserve-native-link-libraries` option
can infer the native GNU/Linux C++ driver's math library from CMake's
evaluated toolchain. See [implicit native C++ link libraries](dependencies.md#implicit-native-c-link-libraries-experimental).

## Build a CMake command-line executable with SwiftPM

For an xxHash v0.8.3 checkout named `xxHash`:

```sh
./build/cmake2spm xxHash xxhsum --executable --cmake-source cmake_unofficial \
  --stage-dir xxhash-swiftpm -DBUILD_SHARED_LIBS=OFF -DXXHASH_BUILD_XXHSUM=ON \
  -DCMAKE_BUILD_TYPE=SwiftPM
printf '' | swift run --package-path xxhash-swiftpm -c release xxhsum -H0 -
# 02cc5d05  stdin
```

The custom CMake configuration selects a custom build type, not
CMake's Debug configuration: [xxHash v0.8.3 sets `XXH_DEBUGLEVEL=1` only for
explicit Debug](https://github.com/Cyan4973/xxHash/blob/v0.8.3/cmake_unofficial/CMakeLists.txt#L29-L44),
and `swift build -c debug` does not recreate that project-specific definition.

`--executable` replaces the public header options. It supports a selected
standalone C/C++ executable or a non-branching chain of in-tree static
libraries with no fixed depth limit. The ordered archive paths must match the configured link command.
The tool and its libraries are built from sources. See the [four-library chain](../examples/76-executable-source-chain/README.md) and the [six-library chain using xxHash](../examples/77-executable-xxhash-chain/README.md). Both explicit executable selection and automatic product discovery support non-branching chains. Use Unix Makefiles or
Ninja; the linker language must match the executable source language.
Internal dependency names may use hyphens, mapped to underscores unless
the result collides. Extra CMake linker flags, system or external link inputs,
branching graphs, and install layouts are not converted.
SwiftPM uses the selected target name (or explicit `--module-name`) for its
executable, not a CMake output-name override.


### Omit or replace compile definitions

Use `--omit-define NAME` if a macro is not needed in the SwiftPM build, or
`--define NAME=VALUE` to replace an existing macro on the selected CMake target.
Unlike `-DNAME=VALUE`, these options do not change CMake configuration or edit
dependency targets. Unknown names and repeated edits to the same name are errors.
Other compile definitions are still validated.

For example, to replace an absolute path produced by CMake with a project-specific
relative string literal:

```sh
cmake2spm . Reader --headers include --stage-dir ../Reader-SPM \
  --define 'DATA_PATH="data/presets"'
```

This changes the macro only; it does not copy data or resolve the path relative
to a resource bundle. Use a resource option separately when the files need to
be packaged.

### Diagnose library sources named main

SwiftPM infers an executable target if a compiled source file is named
`main.c`, `main.cc`, `main.cpp` or `main.cxx` (case-insensitive), even if
the file does not define an entry point. A CMake static or shared library,
including an internal library dependency, can legally use such a filename.
cmake2spm rejects that conversion rather than emitting an invalid library
product. Rename the compiled file in the CMake project before conversion;
cmake2spm does not rename inputs because source names may affect behavior.
Executable targets with a main source file remain supported.

### Validate CMake File API metadata

The converter reads the File API reply index and referenced JSON files only
from real directories and regular files without following symbolic links.
Metadata filenames cannot contain control characters or escape the reply
directory. A single JSON file is limited to 64 MiB; oversized or non-regular
metadata is rejected rather than read without a bound.

CMake configure still executes project code and is not a sandbox. Only run
conversion on a trusted CMake project.

### Diagnose unexpected localized resources

SwiftPM can find localized resources in a `.lproj` folder even when the
manifest lists compiled sources explicitly. Ordinary automatic header
discovery for one local, root-scoped static library excludes otherwise
unreferenced `.lproj` directories containing only regular, direct
`.strings` files from the generated target's scan. Source and install
inputs from the evaluated CMake File API, compiled sources, include
directories, and explicit resources are protected. Mixed contents,
opaque installers, external dependencies, or an explicit resource
plan are not inferred by this path. The source and localization files
remain in the staged package; no default language is invented.
See [automatic localization exclusion](../examples/53-automatic-localization-exclusion/README.md).

For other staged static-library conversions, cmake2spm reports unclaimed
localization directories that may trigger a `defaultLocalization` error.
If a reported directory is not intended for SwiftPM's resource bundle,
pass its path to `--target-exclude` and choose a new staging destination.
This keeps the directory in the staged checkout and excludes only its
SwiftPM scan.

### Direct native Linux pthread and rt links

For an ordinary native Linux static C or C++ target, direct evaluated
`pthread` and `rt` library links are accepted when both the direct and
interface link evidence agree and the actual compiler's first matching
system library is verified. This includes glibc compatibility archives.
The generated linker settings are Linux-conditional; arbitrary system
libraries, custom search paths, cross-compilation, and the compiler
flag `-pthread` are not inferred from these link names. See the
[libuv example](../examples/69-libuv-linux-links/README.md).

## Native libc Threads dependency

For staged or preview independent static C or C++ libraries on native
Linux/glibc 2.34+, a direct PUBLIC or PRIVATE `Threads::Threads` dependency is
supported when the actual built-in CMake FindThreads executable probe
linked successfully without thread-specific flags or libraries and the
evaluated imported target has no usage requirements. The converter
validates native driver and probe provenance; a cached result alone is
not enough. Forwarded, mapped, nonempty or cross-compiled thread
dependencies are not covered. An independently selected static library may be in one
immediate project-owned child CMake directory when the verified
`Threads::Threads` import was created at the project root. See the
[spdlog PUBLIC example](../examples/71-spdlog-native-threads/README.md)
and [PRIVATE Threads example](../examples/72-native-private-threads/README.md).
Multiple independent products can share the same empty root Threads import;
each direct link is proved separately. See the
[multiple-product example](../examples/74-multiple-native-threads/README.md).
A native Threads link can also be verified on a leaf in an otherwise
supported source dependency graph, without dropping the source edge.
Automatic target-scoped source header analysis uses a read-only projection
of the exact semantically empty native import; the converter independently
checks the original graph. Source dependencies and private header boundaries
are retained. A library may directly link both Threads and local static source
dependencies when each direct link has distinct evaluated provenance, no
unproven extra compile/build edges, and no inherited usage at the Threads
link site. For transitive static build dependencies CMake reports at a direct source-link site,
the full reachable source closure and the dependency backtraces must agree.
A shared link command that cannot distinguish the native thread
edge from a source dependency remains unsupported. See the
[source dependency example](../examples/75-native-threads-source-graph/README.md).
A separately proven direct native math link is preserved as a linker setting;
see [threaded libxml2](../examples/73-libxml2-native-threads/README.md).
Direct native realtime and pthread links can also be preserved on the same
owner as the empty Threads import. For deeper source closure validation,
only the previously supported math companion link is accepted on descendants.
See [PRIVATE Threads with explicit native links](../examples/72-native-private-threads/README.md).
For root C libraries with a verified namespaced install layout, the same
Threads proof can be combined with exact configure-generated header
inference. The trace must show the built-in package lookup and direct
link, with no unrelated required-library or generated-file operations.
