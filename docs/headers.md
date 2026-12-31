# Public headers and header-only dependencies

[Documentation index](README.md)

## Detect a public include directory

Choose a header layout before converting a library:

- `--headers DIR`: expose a conventional public include directory. SwiftPM can
  generate a module map if the directory does not have one.
- `--header FILE`: repeat for an explicit module map over selected headers.
- `--export-header FILE[=DEST]`: repeat to copy selected headers into a staged
  public directory; preserve the include path using `DEST` when needed.
- `--auto-headers`: infer the directory in the supported case below.

Paths are relative to the input package root. Executable mode does not accept
public-header options.


With CMake 4.5+ (File API codemodel v2.12), replace the explicit header options
with `--auto-headers`:

```sh
./build/cmake2spm examples/01-c-adder/CAdder CAdder --auto-headers --print-manifest
```

This uses the selected library's public include metadata, not its private
compiler search paths. It requires exactly one existing directory below the
package root and rejects system, language-specific, build-tree, external,
and symlinked paths. If there is no unique supported directory, use an
explicit header option instead. Explicit options still work with CMake 4.2+.

## Export a C interface from a mixed C/C++ library

For a supported standalone static library with both C and C++ sources,
use `--export-header src/api.h=api.h` to expose only the C interface instead
of the entire source include directory. This does not rewrite C++ headers or
generate C wrappers. Select an existing C-compatible header and export any
headers it includes, preserving their relative paths. Use `extern "C"` in
the header when its functions are implemented in C++.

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

## Combine public source headers and private INTERFACE links

For a staged, single-product static library, opt in to exporting public
headers from local static dependencies with `--export-dependency-headers`.
The converter stages those dependencies' headers under `SwiftPMHeaders/`.
It also accepts headers from a verified mapped static XCFramework along
a proven CMake public link path. A private link or an include directory
added by hand does not establish that path.

A non-imported CMake `INTERFACE` library can forward a private link to a
local static library or to a static archive matched by a `binaryTarget`
mapping. Use `--forward-private-interfaces` for that case. The wrapper
does not become a SwiftPM target. A wrapper can also forward multiple distinct
project-owned static branches without additional usage requirements. In a
source-only package, the converter can prove nested PRIVATE source links and
direct native math links recursively. Repeated links, direct-link overlap,
a forwarded root also reachable through another branch, arbitrary external
links and PUBLIC forwarding remain rejected. Proven shared transitive static
dependencies are converted once across branches (see the
[shared xxHash example](../examples/80-private-interface-shared-source/README.md)).
Nested project-owned INTERFACE forwarding trees with no additional usage
requirements can also be flattened in source-only mode (see
[nested wrapper example](../examples/81-nested-private-interface-source/README.md)).
The private headers stay private. See the
[three-leaf C++20 example](../examples/78-private-interface-source-leaves/README.md)
and [recursive xxHash/cJSON example](../examples/79-private-interface-source-graph/README.md).
With automatic reuse of existing macOS XCFrameworks or an explicit macOS binary
map, a flat wrapper may also forward named local static imports and ordinary static
source leaves. An explicit map also supports a nested project-owned wrapper tree
with distinct named static binary/source leaves (see the [mixed example](../examples/82-private-interface-mapped-binaries/README.md)).
Recursive source links within binary compositions, raw/remote archive mixtures,
automatic nested binary inference and fetched compositions retain the existing restrictions. Add `--private-interfaces` separately
for implementation-only header-only dependencies. These options can
work together with local static XCFramework mappings:

```sh
cmake2spm ./sdk Top --headers top/include --export-dependency-headers \
  --private-interfaces --forward-private-interfaces \
  --package-map ./package-map.json --stage-dir ./SDKPackage
```

This does not infer support for arbitrary INTERFACE usage requirements,
external Swift package products, dynamic binary mappings, generated inputs,
or FetchContent graphs. A mapped archive must still match the compatible
XCFramework slice.

### Narrow target paths with public static dependencies

For staged conversion or manifest preview, a conservative read-only preflight
can automatically select this layout when multiple selected or discovered local
static source libraries have proven PUBLIC or PRIVATE links, disjoint source
and header directories, a common supported language standard, and no extra
compile settings or unsupported dependencies. Other graphs retain their
previous layout. In-place conversion remains unchanged.

Use `--narrow-target-path` to explicitly request this layout when multiple selected or automatically discovered
static library products link a graph of local static libraries through `PUBLIC`
links. The converter infers public header staging from the evaluated direct
PUBLIC links, then applies the same validation as `--export-dependency-headers`.
For a single named library with explicit headers, pass both flags as before.
Use C throughout the graph or the same explicit ISO C++17 or C++20 standard
for every C++ target. Dependencies can have multiple levels and be shared by
several parents. CMake must report each dependency include root through a verified
direct link to the owner or to an intermediate dependency. Each target needs
its own non-overlapping directory below the package root. Extra include paths
and mixed C/C++ targets or graphs are not supported. A proven acyclic graph of
PRIVATE static dependencies may be attached to PUBLIC targets in either a C
or a same-standard C++ graph.

```sh
cmake2spm ./sdk Root --headers root/include --export-dependency-headers \
  --narrow-target-path --stage-dir ./SDKPackage
swift build --package-path ./SDKPackage
```

If `Root` links `Left` and `Right`, and both link `Leaf`, `Leaf` is emitted
once as a target and `Root` remains the only product. Each target gets its own staged
`SwiftPMHeaders/` directory below its target path. This changes where SwiftPM
looks for sources and headers; it does not remove files from the staging copy.

For two or more products, omit target-specific header flags so the converter
can infer each selected library's public include directory.

```sh
cmake2spm ./sdk RootA RootB \
  --narrow-target-path --stage-dir ./SDKPackage
swift build --package-path ./SDKPackage
```

If `RootA` and `RootB` both link `Shared` publicly and `Shared` links
`Hidden` privately, the manifest publishes `RootA` and `RootB` as separate
products and contains one target each for `Shared` and `Hidden`. Only
`Shared` and `Hidden` receive the scoped PRIVATE header copies. The
consumer can use both products together without exposing the PRIVATE header.
Each selected product needs a distinct existing public include directory.
A shared dependency reached through verified PUBLIC links can itself be
selected as a third product:

```sh
cmake2spm ./sdk RootA RootB Shared \
  --narrow-target-path --stage-dir ./SDKPackage
swift build --package-path ./SDKPackage
```

`Shared` appears once in `targets` and is available both as a dependency and
as a product. Consumers can depend on `Shared` without either root product.
Omit the target names to discover the project-owned static library products
and infer their public header directories:

```sh
cmake2spm ./sdk --narrow-target-path \
  --stage-dir ./SDKPackage
swift build --package-path ./SDKPackage
```

This mode includes independent libraries as well as shared PUBLIC dependencies.
In C or C++ graphs, a source library reached exclusively through proven PRIVATE links
can also be selected as an independent product:

```sh
cmake2spm ./sdk RootA RootB Hidden \
  --narrow-target-path --stage-dir ./SDKPackage
swift build --package-path ./SDKPackage
```

The original `Hidden.c` belongs to exactly one implementation target,
`Hidden_cmake2spm_impl`, with an empty module map. Private owners depend on
that target as before. An independently selected `Hidden` product has a
separate Clang target under `SwiftPMPrivateProducts/Hidden`, exposing the
original headers and linking the same implementation. It contains only a
generated C or C++ translation unit, not another copy of the original source.
A consumer choosing only `RootA` cannot import `Hidden` or include its
private header. A consumer choosing `Hidden` can use it independently, or
alongside the other products.

This applies to explicitly selected and automatically discovered C or same-standard ISO C++17/20 source
libraries whose outgoing source links are all proven PRIVATE, with no
extra compile settings and no incoming PUBLIC edge. Dependencies may be
nested: if `Hidden` links another implementation library privately, each
can be independently selected without exposing its headers to the parent
product. A C++ implementation may also carry the native math link (`m`)
resolved by CMake; it remains on the single implementation
target and is not repeated on the public facade. Other additional links
and name or directory collisions are rejected.
The mode still rejects PUBLIC links from a scoped PRIVATE implementation,
ambiguous mixed-visibility edges, discovered executables or shared libraries,
and mixed C/C++ graphs.
Use CMake options or an explicit product subset to exclude unsupported
targets; nothing is silently dropped.

For a C++17 graph, give each CMake target an explicit ISO C++17 language
mode (for example, set `CMAKE_CXX_STANDARD 17`,
`CMAKE_CXX_STANDARD_REQUIRED ON`, and `CMAKE_CXX_EXTENSIONS OFF` before
declaring the targets; use `20` instead of `17` for C++20). The generated Clang
module maps require C++. The consuming Swift target must enable
`.interoperabilityMode(.Cxx)` and use the same C++ standard for the imported
headers. This uses Clang modules, not C++20 language modules.

In this mode, conversion rejects extra compile definitions and compiler flags
for C++ targets rather than assume that Swift importers inherit those settings.
The integration test uses unchanged pugixml v1.15 sources in a fixture with
separate include directories, and builds independent Swift and C++ consumers
in both C++17 and C++20 modes. The C++20 public header uses `std::span`.
Other language standards and arbitrary C++ APIs are outside that verification.

<a id="keep-a-private-c-dependency-out-of-public-headers"></a>

### Keep a private dependency out of public headers

A local static target in the PUBLIC graph may link local static dependencies
privately, including dependencies that are shared by several owners or that
link further PRIVATE dependencies. CMake must identify every direct link and
the include roots it adds. All targets must use the same language, and C++
targets must use the same explicit ISO C++17 or C++20 standard.

For example:

```cmake
target_link_libraries(Root PUBLIC Mid)
target_link_libraries(Mid PRIVATE Detail)
target_link_libraries(Detail PRIVATE Helper)
```

The generated Swift package contains four targets, but only the selected
`Root` product. SwiftPM builds and links `Detail` and `Helper`; their Clang
module maps export no headers. A target gets local copies of its own private
headers (if it is a private dependency) and those of its proven direct PRIVATE
dependencies. In this example `Mid` can include `Detail`, and `Detail` can
include both its own headers and `Helper`'s headers, but `Mid` cannot include
`Helper`'s headers through the private link.

The copies are staged under each target's `SwiftPMPrivateHeaders/` directory
and referenced through target-local `.headerSearchPath` settings (`cSettings`
for C or `cxxSettings` for C++). Public headers must not include private
headers. This preserves compile-time header visibility; it is not removal of
files from the package.

The converter rejects cycles, dependencies with both PUBLIC and PRIVATE
incoming edges, PUBLIC links from hidden targets, unproven or ambiguous include
roots and extra compile flags or definitions. Target and include-root
directories must be disjoint. Tests cover shared PRIVATE dependencies in C and
C++ and nested PRIVATE dependencies in C and C++20, including an unmodified
pugixml v1.15 source dependency.

## C standard header preludes

Some C libraries require standard headers to be included before their public
headers. Swift's automatic Clang module import cannot assume that ordering.
For a standalone local static C library with exact exported public headers,
repeat `--public-header-prelude` with the required standard C names (for
example, `stddef.h` and `stdio.h`). The converter generates an umbrella
header including the requested standard headers first, then the exact
public export set, plus an explicit module map. Original headers are not
modified. Supported names are `stddef.h`, `stdint.h`, `stdbool.h`,
`stdio.h`, `stdlib.h`, `string.h`, and `limits.h`; arbitrary paths and
duplicates are rejected. See [the libjpeg-turbo example](../examples/59-public-header-prelude/README.md).

### Separate installed header and implementation directories

For a bounded local project with one static C library, cmake2spm can
identify public headers installed in a separate direct source directory
and a library defined below a second source directory. It requires direct
evaluated installation rules, exact public include roots, and direct
configure-file evidence for the public and private build-root headers.
Private generated headers remain compile inputs; only the installed
headers enter the public module. Additional products, ambiguous installs,
arbitrary configure generators and unaccounted outputs are rejected.

See the [split-directory example](../examples/62-split-installed-directories/README.md).
Root CMake package-config and pkg-config files, selected-target exports,
standard CPack configuration, and directly installed source manual pages
can coexist with this layout. Only the evaluated and trace-proven metadata
is accepted; generated packaging outputs are not staged as compile inputs.
See [the packaging metadata example](../examples/63-split-installed-package-metadata/README.md).
The implementation directory may directly write and include a bounded
CMake script with literal C source and private header lists. The bytes
must match the configure trace and the C source list must match the
evaluated target exactly. The script is not staged; other executable
CMake syntax is rejected. See [the source-list example](../examples/64-configured-source-list/README.md).
An unused empty imported `Threads::Threads` target may be present when
a direct built-in FindThreads configuration probe succeeds. The converter
verifies the imported target and its provenance and rejects linked or
nonempty interfaces. See [the Linux probe example](../examples/65-unused-threads-probe/README.md).
A bounded configuration may also use a single traced project-local
configure module for compiler checks and flags, with no arbitrary
file writes, and a root helper writing the exact literal source list.
Built-in CMake modules must not be shadowed. The actual
[c-ares automatic example](../examples/66-cares-automatic-headers/README.md)
combines these proofs; unsupported module code or unaccounted outputs
still fail closed.

### Namespaced installed headers with configure outputs

A sole root static C library can expose a source include directory and
a build include directory with a common public namespace. The converter
uses an exact installed header list and direct bounded configure trace
to preserve the namespace, including generated public headers below it.
Private root configuration headers remain compile inputs. Source-only
documentation and proven generated package configuration or installed
helper scripts are not treated as library code. The selected native
math link can be retained. See the verified
[libxml2 example](../examples/68-libxml2-automatic-headers/README.md).

## Explicit module entry header

A public include directory can contain headers for incompatible operating
systems. SwiftPM's umbrella-directory module map may import those headers
even when the library's own entry header conditionally includes only the
right ones. With an explicitly selected standalone static C target,
`--auto-headers --module-header uv.h` (or `--headers include --module-header
uv.h`) generates a Clang module map naming only the entry header. The file
is relative to the public header directory, not the project root. All
existing public header files remain present; their bytes are unchanged.
Alternatively, use `--auto-module-header`. If no target is supplied, the
evaluated CMake project must contain exactly one project-owned static
library, with no other library or executable products. When using this
opt-in, explicitly preserved compiler flags are also accepted for that
single inferred library; their local-package restriction is unchanged.
This opts in
to a narrower proof: exactly one top-level C header, nested headers all
reachable through literal includes, no unknown public payloads, symbolic
links, ambiguous paths or existing module maps. It leaves conditional
includes to Clang; it does not determine which operating-system headers
are active or rewrite any source. If the proof fails, explicitly select
the entry with `--module-header FILE`. Without either option, conversion
behavior is unchanged.
It requires staging or preview and rejects an existing module map, a
missing header, symlinks, and combinations requiring alternate header layouts.
See [libuv](../examples/70-libuv-module-header/README.md).
