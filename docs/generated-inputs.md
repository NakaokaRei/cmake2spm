# Generated files and runtime resources

[Documentation index](README.md)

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

Use repeatable `--stage-exclude PATH` to omit an existing, project-relative
regular file or directory from the disposable discovery or staged conversion
copy. This is useful for local CMake build directories or checked-in generated
manifests (`--stage-exclude Package.swift`). Excluded inputs must not be
required for the configured build; choose the matching CMake options (for
example, turn off tests). Symlinks and paths outside the project are rejected.
Files outside excluded paths still follow the regular-files-only staging rules.

Use repeatable `--generated-source BUILD_SOURCE_FILE` with `--stage-dir` for
a `.c`, `.cc`, `.cpp`, or `.cxx` file already present immediately after CMake
configure. Paths are relative to the configure output and copied to the same relative path in
the staged package. Each selected file must be compiled by the chosen
target graph; it cannot replace a checked-in file or follow a symlink.
This does not run any build-time generators or custom commands. For miniz
with `-DAMALGAMATE_SOURCES=ON`, the explicit alternative is to stage
`amalgamation/miniz.c` with this option and `amalgamation/miniz.h` with
`--generated-header`, then export the header.

Ordinary staged discovery also infers the complete source and header inputs of a
dependency-free root static C or C++ library when CMake lists every generated file
as a source, all are already regular canonical files in a single public
build include subdirectory, and that directory contains exactly those files.
A compiled source must be in the actual sole matching C or C++ compile group,
and generated headers must not be compiled or shadow source-tree files. The converter
mirrors the inputs and exports only the listed public headers separately, so
SwiftPM compiles the generated sources but not the original collection.
CMake build-rule outputs, utilities required by the selected target, extra
files, named C++ modules, or ambiguous include roots remain unsupported. See the
[miniz amalgamation example](../examples/39-miniz-amalgamation/README.md) and
[configure-generated C++20 example](../examples/54-configured-cpp-source/README.md).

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

### Infer an evaluated installed header group

Ordinary staged or preview discovery can also use a CMake directory's
explicit file installer to infer the public header set of a selected local
static C library with no build or link dependencies. The installed archive
must match the selected target, and that target must be the only library
in its CMake directory. The explicit header installers must identify the same
include destination, with unique file paths; every file must match one of the two evaluated
public source/build include directories also used by the C compiler, and
every generated input must already exist and have a nonconflicting staged
destination. Unknown build inputs, ambiguous installers, and other library
owners are rejected. Known CMake and evaluated installed package metadata
are not exported. This uses actual File API installer metadata; it never
calls cmake --install or builds the archive during conversion.
See [ordinary miniz](../examples/39-miniz-amalgamation/README.md),
[cmark](../examples/40-cmark-installed-headers/README.md), and
[split installed headers](../examples/55-split-installed-headers/README.md). A sole root C library whose
compiled files and installed source headers occupy one direct source
subdirectory can also export its configured public headers from the binary
root, including a proven native math link. Build-tree metadata is accepted
only for exact installed package files and narrowly verified configure
outputs (byte-identical installed documentation copies, the selected
target's build-tree export, and CPack configuration). See
[Expat](../examples/57-expat-installed-local-flags/README.md). A root C library
without interface includes can also qualify when the actual compile roots
are a source subdirectory and the binary root: the root configure trace
proves all generated public/private headers, and bounded direct local
include-script trace evidence accounts for packaging outputs. See
[libjpeg-turbo](../examples/58-libjpeg-turbo-configured-headers/README.md).

A library without evaluated interface include directories may also qualify
when the C compiler searches exactly two direct configure-time directories:
the public one contains only the installed generated headers and
byte-identical copies of explicitly listed installed source headers, while
the private one contains only its listed configuration headers. No private
headers are exported and the original search order is preserved. Both
directories must have new, nonconflicting destinations.
See [Jansson](../examples/41-jansson-installed-headers/README.md).

For source-only static C libraries with no build dependencies, an explicit
installed header can also establish the public API when it is a listed
non-compiling source in the target's own source directory. Interface include
paths must be absent, and compile include paths must be absent or identify
only that same directory;
the existing validated native math link is supported. An absolute CMake
include destination is accepted only inside the evaluated installation prefix.
See [cJSON](../examples/42-cjson-installed-headers/README.md).

For a source-only C or C++ static library whose sole evaluated compile and
interface include directory is the package root, the explicit installed
header set also provides a public header directory below that root.
The C++ case retains normal C++ compile-settings validation and accepts
only one local source language with no explicit link dependencies.
See [TinyXML-2](../examples/45-tinyxml2-installed-headers/README.md).

A root-include C++ library can also preserve a namespaced header path when
its installed include destination exactly matches the source-relative
header parent. Automatically selected hyphenated CMake target names follow
the existing SwiftPM underscore normalization rule. See
[double-conversion](../examples/46-double-conversion-installed/README.md).

When the selected CMake source directory is nested inside the staged
checkout, an explicit installed header group can also identify the public
subset of a sibling library directory. All compiled C sources and installed
headers must belong to the same canonical local directory; its sole ordinary
interface and compile include paths must agree. The generated package keeps
the original implementation include path. For the proven flat C include
directory, it follows literal quoted and angle-bracket local header
includes from the declared installed files, including transitive
dependencies. Nested paths, missing quoted headers, macro-based includes,
symlinks and unsupported preprocessing directives are not inferred.
Unrelated headers remain private. See [LZ4](../examples/43-lz4-installed-headers/README.md).

A sole static C library in a direct CMake child directory may also install
a public header directory using the exact
`install(DIRECTORY ... FILES_MATCHING PATTERN "*.h")` form. Its source and
two build include roots must agree with the evaluated compile and interface
include paths, and every configure-generated header must appear in an
explicit installed file group. The CMake File API directory entry is
corroborated by the exact generated header-only install rule; the rule is
not executed. Unknown filters, symlinked files, competing concrete targets,
or unproven build inputs are not inferred.
See [libcbor](../examples/47-libcbor-installed-directory/README.md).

For a sole root static C library with explicit installed public headers
and source/build root include directories, an ordinary unlisted private
header may be staged when its actual direct configure-file call is
corroborated by the bounded expanded configure trace. All build header
and metadata inputs must be accounted for; the initial proof allows only
known read-only configuration operations and a configure-only documentation
child. Unproven subprocesses, header mutations, and extra generated inputs
are rejected. See [json-c](../examples/49-json-c-traced-private-header/README.md).

Two or more source-only static C libraries in the root CMake directory may
also expose separate installed header groups if each non-compiling header
source and compiled C source has exactly one owner, each archive installer
matches, and every local dependency is a proven direct PUBLIC link.
Native math links are preserved. No interface include directories are
required. Selecting a product also stages the public headers of its linked
source-library dependencies, without making the dependencies separate
products unless selected. See [cJSON Utils](../examples/44-cjson-installed-graph/README.md).


When an exported root header named after its SwiftPM target (including
case-insensitive matches) has nested
header directories alongside it, cmake2spm emits an explicit
`module.modulemap` listing the exported headers. This avoids SwiftPM's
ambiguous implicit umbrella-header layout without changing the includes.
For flat C header layouts, an explicit module map also lists the exact
public headers when the literal include closure of the inferred umbrella
does not cover a separately installed sibling header. An unproven closure
or a flat C++ layout keeps its existing implicit module map.

### Infer a PUBLIC HEADERS file set

A selected local static C or C++ library can declare its exact public
headers with `target_sources(PUBLIC FILE_SET ... TYPE HEADERS)`. Ordinary
staged or preview discovery recognizes PUBLIC HEADERS sets whose canonical
source and build bases are within or enclose the selected target's source and
build directories, respectively. Separate source-only PRIVATE HEADERS sets
are allowed without exporting their members. The evaluated compile include
directories must match the union of the declared bases, and the interface
include directories must match the PUBLIC bases.
A source header may belong to one PUBLIC and one or more PRIVATE HEADERS
sets when all those memberships have the same canonical base and distinct
direct `target_sources` backtraces. The complete `fileSetIndexes` membership is
used rather than the latest singular index; the public header is exported
once, while PRIVATE-only headers remain unexported. If the latest set is
PRIVATE, CMake can omit the shared header from `interfaceSources`; only
the proven overlapping source membership permits that omission.
Ambiguous membership cannot fall back to exporting an overlapping PRIVATE
include directory during automatic discovery.
Every public header must also be a non-compiling member of the selected
target's evaluated sources, with a direct target_sources backtrace. A
configure-generated public header must already exist in the selected
target's build directory; it cannot overwrite a source input. The converter
preserves the declared header paths relative to the file-set bases, exports
only those files and retains normal compile/link settings validation.
Unlisted build headers, symlinks, conflicting names, other file-set kinds,
build utilities, and compiled dependency graphs are not inferred by this
path. A native literal math or Linux dl link remains subject to the
normal linker validation. This uses the evaluated file-set declaration,
not an install or build command.

See [PUBLIC header file set](../examples/50-public-header-fileset/README.md)
[MaterialXCore](../examples/51-materialx-core-fileset/README.md), a C++17
library with source and configure-generated headers, and
[multiple public/private file sets](../examples/52-multiple-header-filesets/README.md)
with independent source and generated include roots, and
[overlapping header memberships](../examples/56-overlapping-header-file-sets/README.md)
with both declaration orders.

### Infer configure-generated headers

For a standalone static library with no build or link dependencies, use
`--auto-configured-headers` in staged conversion or preview. It collects
existing ordinary header inputs explicitly listed in the selected library's
actual File API sources and verifies that evaluated build include
subdirectories contain exactly those inputs. For a root-level standalone
library it also recognizes an unambiguous top-level configure_file call from
the same expanded CMake trace: an existing canonical source header template
(.h.in or another supported header extension with .in), an absolute output
under a build include subdirectory with the matching filename, and either no
extra arguments or @ONLY. Multiple traced writes and root-level file
mutations or opaque subprocess/subdirectory operations disable this additional
inference; explicitly listed inputs keep their existing validation. It does
not stage the trace or arbitrary files written during configure. See the [small root configure example](../examples/37a-unlisted-configured-header/README.md) and [libyaml](../examples/37-libyaml/README.md) for
an unlisted header. Missing, symlinked, shadowed or unproven files, generated
C/C++ inputs, and externally linked graphs are rejected rather than inferred. With automatic public headers, a build include
that mirrors the same ordinary source include subdirectory is merged; distinct
public roots remain unsupported. No generator utility is executed.
Ordinary staged product discovery tries the File API source proof for
independent static libraries. If the root CMakeLists contains a configure_file
hint, it also collects the root trace during the same configure; that hint
alone is never output evidence. Only a sole concrete root with no other
evaluated target can use unlisted trace inputs automatically, as in the
libyaml example without a target or header flag. If every selected root's configured header and
build include can be proven, the converter stages a deduplicated union and
keeps the public include proof per owning target. Otherwise it leaves the
existing conversion checks unchanged; it never executes a utility or stages
unproven headers. The [libogg example](../examples/34-libogg/README.md) works
without a target or header option. The [independent products example](../examples/35-configured-multi-product/README.md)
shows multiple roots with separate generated public inputs. Ordinary discovery also supports a proven acyclic local PRIVATE static graph
with private configure-generated headers: the direct and reachable link,
compile and order evidence must agree, and each build include is validated
against its owning target's headers. The [nested PRIVATE example](../examples/36-private-configured-graph/README.md)
publishes only the selected product. For staged single- or multiple-product conversion,
a separately scoped PUBLIC source graph can also infer configure-generated
headers that remain PRIVATE implementation inputs. Each generated file must
be a listed non-compiling source of exactly one owner, and the evaluated
build include must be a direct ordinary private target_include_directories,
with a byte-identical staged mirror below that target's directory. Public
header export and dependency links retain their existing strict proof. See
the [C and C++20 examples](../examples/38-public-configured-graph/README.md).
For a selected existing static arm64 macOS or iOS XCFramework graph using
`--auto-xcframework --export-dependency-headers`, an ordinary local static
library reached through PUBLIC or PRIVATE source links can likewise infer a private
configure-generated header, including a source leaf of a proven PRIVATE
INTERFACE forwarding tree. Ordinarily it is listed by exactly one target
in the File API sources. It must already exist in the build directory and
account for the files in an ordinary private build include. The converter validates
ownership again for each target (including private forwarding targets).
No `--generated-header` or `--prebuilt-header` argument is needed for this
case; it does not infer or execute utilities or expose generated PUBLIC
headers. A root-level `configure_file` output need not be listed in
`target_sources` if the full evaluated configure trace proves a unique
canonical output and exactly one private include owner. The trace proof
is restricted to ordinary root projects: it refuses included project code,
opaque writes, custom build-rule declarations and competing configure calls.
Listed inputs still use the existing File API proof. See
[example 83](../examples/83-public-binary-source-graph/README.md#infer-unlisted-root-configured-headers).
PUBLIC generated header propagation, utility edges, unlisted outputs
from subdirectory projects and ambiguous build inputs are not inferred
by this graph mode.

For an existing local static arm64 iOS XCFramework, a single selected
ordinary static source graph can also infer private configure-generated
headers with `--auto-xcframework --export-dependency-headers`, including
runtime resources. The owning target must meet the same private-header
proof. Explicit `--generated-header` entries must match the inferred
headers exactly; they cannot bypass the proof. Configure separately for
`iphoneos` or `iphonesimulator`. Explicitly named configure utility headers use the separate proof below.
PRIVATE INTERFACE forwarding, dynamic frameworks and inferred archive
packaging are not included in this iOS mode. See [example 84](../examples/84-ios-configured-header-graph/README.md).

### Infer a header named by a utility mapping

For a selected existing static arm64 macOS or iOS XCFramework graph using
`--auto-xcframework --export-dependency-headers`, an explicitly mapped
`--prebuilt-header UTILITY=BUILD_RELATIVE_HEADER` may name a file absent
from the source tree. If the expanded root trace proves its unique
`configure_file` output and the File API proves one direct static source
owner with an order-only utility edge and an exact private include, the
converter stages the header without a duplicate `--generated-header`.
The mapped utility is not run; custom commands, declared byproducts,
opaque writes, overlapping/public/borrowed includes and ambiguous
ownership remain unsupported. Existing source-tree prebuilt headers
retain their previous behavior. This is not implicit utility execution
or automatic inference of an undeclared utility.
See [example 83](../examples/83-public-binary-source-graph/README.md#infer-a-configured-header-for-an-explicitly-mapped-utility)
and [example 84](../examples/84-ios-configured-header-graph/README.md#declare-a-utility-dependency-for-a-configured-header).
On iOS this is restricted to a single selected ordinary static source graph,
with each named utility header inferred from its configure output; mixing
source-tree prebuilt headers, explicit generated-header paths, forwarding,
or dynamic frameworks is not supported by this mode.

### Use a previously generated header from the source tree

If a library declares `add_dependencies(MyLibrary generate-definitions)` only
to refresh a header during CMake builds, generate that header once with your
normal project workflow and then opt in:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage \
  --prebuilt-header generate-definitions=include/my_sdk/definitions.h
```

Except in the inferred utility-header mode above, the header must already
exist in the project **or** be an explicit `--generated-header` destination
produced during the same CMake configure. In all cases it must remain under
an evaluated include directory of the consumer.
The converter checks that the generated header was actually staged; merely
creating a file in the source tree during configure is not sufficient.
It does not run the utility and omits only the proven,
direct, order-only dependency on the named utility. Repeat the option for each
header you rely on, and regenerate and reconvert when its inputs change. Do
not use this option for a utility that also generates sources, sets required
build state, or produces other inputs you have not prepared. An undeclared
utility or unsupported link still fails. See the [libpng example](../examples/32-libpng/README.md)
for a header staged during configure and associated with its direct utility.
The [build-only include example](../examples/33-configured-header-build-include/README.md)
also supports an exact mirrored build-relative path from the consumer's
ordinary evaluated build include. A different staged alias is not treated
as evidence for the original build include. Automatic reuse of existing static
arm64 macOS XCFrameworks through proven PUBLIC C++ and PRIVATE INTERFACE
dependencies also permits a previously generated header in a direct source
consumer, including a dependency of the selected library. The same graph
can stage the header from the configure directory with `--generated-header`
and the matching `--prebuilt-header` path. Generated destinations cannot
overlap an XCFramework. See
[example 83](../examples/83-public-binary-source-graph/README.md#add-a-prebuilt-utility-header).


### Explicitly build a header-generating CMake utility

When the header does not exist after configure but is an explicitly declared
build output, use `--build-header UTILITY=BUILD_HEADER` (repeatable):

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage \
  --build-header generate-definitions=generated/definitions.h
```

This is an **opt-in execution of trusted CMake project code**, not a security
sandbox or a conversion to a SwiftPM build-tool plugin. It requires one
selected ordinary static source library and a disposable staged/preview
conversion with single-configuration Ninja or Unix Makefiles. Each named
utility must be a direct `add_dependencies` target of that library. The
converter validates the local non-compiling utility dependency graph and the
exact CMake File API generated-rule provenance for each requested header
before invoking `cmake --build --target`. A utility with compiled/link inputs,
unknown order dependencies, missing/mismatched output, or changed staged
source tree or File API metadata is rejected. The header must not exist in
the source or configure directory before the utility runs. No arbitrary
compiled dependency or build-generated C/C++ source is included by this
option. The original CMake project is not used as the working source tree;
only the verified mirrored headers are included in the generated package.
`--print-manifest` also materializes the requested headers in a disposable
copy, with build diagnostics on stderr.

The [small named utility example](../examples/36-build-header-utility/README.md) compares explicit and inferred staging against native CMake.
The [libpng example](../examples/32-libpng/README.md#run-the-real-awk-header-generator)
exercises its real AWK-based utility graph without modifying upstream CMake.

If the selected library declares each generated header as a source in CMake,
`--build-header-utility UTILITY` can infer the output paths from that library's
evaluated File API and the selected utility's generated rules. It still
requires explicit selection of trusted utilities; it never executes an
unrequested build target. Every generated header must have exactly one
selected utility owner, and generated C/C++ sources, already-existing build
headers, missing rules, or overlapping utility ownership are rejected before
execution. The flag is mutually exclusive with `--build-header`.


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

## Bundle explicitly selected runtime resources

Resources work with local static-library graphs or one standalone shared
library. For a shared library, SwiftPM still emits a `.dynamic` product; the
resource bundle is exposed by a separate Swift library product. Shared-library
link graphs remain unsupported. Resources can be combined with an explicit local
`--generated-header` or `--prebuilt-header`; their existing validation rules
still apply. A local static library may also bundle data alongside a verified
local XCFramework `binaryTarget` mapping. The XCFramework and its linked
archive cannot also be selected as resources. Automatic reuse of existing
local arm64 macOS static XCFrameworks through a proven PUBLIC C++ source
graph or nested PRIVATE INTERFACE wrapper can also be combined with runtime
resources, including configure-generated data (see [example 83](../examples/83-public-binary-source-graph/README.md#add-runtime-resources)).
Remote binary targets and Swift
package product mappings remain unsupported with resources. Both FetchContent
source modes can bundle existing project-owned files with `--resource`.
Resources inside a dependency snapshot are rejected. This combination does not
support `--configured-resource` or `--package-map`.

For a local static library and its in-project static dependencies,
repeat `--resource FILE` in staged mode to
bundle existing data files and retain their project-relative locations:

```sh
cmake2spm input Example --headers include --stage-dir /tmp/ExamplePackage \
  --resource assets/defaults.json --resource assets/rules/table.csv
```

Use `--resource-dir assets` instead to select every file recursively under that
project-relative directory. Paths are preserved, so `assets/rules/table.csv`
is still available at that path in the bundle. You can repeat the option and
combine it with individual files, but selecting the same file twice is an error.
A directory must contain at least one file, and the entire selection fails if
it contains a symlink, unsupported file, or a file removed by a staging exclusion.
Empty subdirectories are not copied.


For an explicitly named runtime data file with another suffix, repeat `--resource-extension .onnx` or `--resource-extension .gz` as needed. This adds accepted suffixes without discovering files automatically. Compound names such as `model.yml.gz` use their last suffix (`.gz`). Files are copied byte for byte, not opened or decompressed. Symlinks, paths outside the selected root, CMake metadata, and files used as compile sources, headers, or module maps remain unsupported.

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
converter does not rewrite C/C++ resource lookup or automatically import
installation trees or test fixtures.

For a standalone static C library with a private `--system-sqlite3`
dependency, an already-created database can be selected with
`--resource path/to/data.db`. Open the resolved resource path in the
library, typically read-only. The SwiftPM resource bundle includes the
database, not SQLite itself. This option does not run a CMake build-time
database generator.

### Bundle data produced by CMake configure

If a supported library expects an asset created by CMake's configuration
step, name its path relative to the **top-level CMake build directory** with
`--configured-resource BUILD_FILE`:

```cmake
configure_file(defaults.json.in "${CMAKE_CURRENT_BINARY_DIR}/assets/defaults.json" @ONLY)
```

```sh
cmake2spm input Example --headers include --stage-dir /tmp/ExamplePackage \
  --configured-resource assets/defaults.json -DDEFAULT_LIMIT=42
```

This snapshots the resulting file into the same `Data` directory, preserving
its relative path. It can be combined with `--resource` for checked-in assets,
as long as the paths do not collide. `--print-manifest` validates the named input
and previews the manifest without leaving a staged package. Neither conversion
nor the generated Swift package runs `cmake --build` to produce data. Files
created only at build time, symlinks, CMake metadata, shader compilation and
Qt resource embedding are outside this mode.

The staged package contains a snapshot taken at conversion time. Both
`swift build -c debug` and `swift build -c release` bundle the same file
from that package. To get different data, rerun the conversion into a new
stage directory with the CMake inputs for that asset (for example,
`-DDEFAULT_LIMIT=64`). [Selecting a CMake configuration](conversion.md#select-a-cmake-configuration)
with `--configuration` chooses a model from CMake's output; it doesn't change
the cache inputs that generated the file.
