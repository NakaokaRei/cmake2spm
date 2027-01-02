# External dependencies

[Documentation index](README.md)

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
slice for the configured destination. The general mapping mode supports a
single macOS architecture. See below for the narrower iOS mode. On Apple Silicon, a toolchain file is accepted if
CMake evaluates it to native arm64, the selected Xcode macOS SDK and its
AppleClang compilers, and the archive contains only arm64 macOS objects.
An explicit `CMAKE_OSX_DEPLOYMENT_TARGET` is emitted as the SwiftPM macOS
minimum when the evaluated compile flags agree. The matching arm64 macOS
triple and minimum-version flags are omitted from the manifest. Archives built
for a newer macOS minimum or a conflicting `--macos-minimum` are rejected.
Alternate sysroots, non-matching target triples, and compiler driver arguments
are not supported.
To inspect a generated manifest on Linux, use Python 3 (standard-library plist parsing) and specify
`-DCMAKE_OSX_ARCHITECTURES=arm64` or `x86_64`. The bundle name must match its SwiftPM module name.
The imported include path must be the slice's `Headers` directory. A module map
is required unless the XCFramework is local and linked directly and privately
by a static library with only C++ sources. In that case its implementation may
include the headers textually without a map. This does not make the binary
importable from Swift or support including its headers from a public header.
The converter emits one local binary target per mapping and preserves the
direct link on the consuming source target.
No absolute library or header paths are emitted. Use `--stage-dir` to produce
a standalone package copy. This mode does not turn a bare `.a` into an XCFramework.

With `--forward-private-interfaces`, the named local import can also be the
single dependency of a project-owned `INTERFACE` target that the static source
library links `PRIVATE`. The wrapper may not add its own usage requirements.
The converter validates the imported archive and its headers and emits only
the source and binary targets, not a SwiftPM target for the wrapper. This
case still requires a module map. On macOS, a flat wrapper or nested
project-owned wrapper tree may also forward multiple distinct named local static
imports and ordinary local static source leaves using an explicit map. Each binary
is validated independently; wrappers must not add usage requirements or repeat
leaves. See the [mixed binary and source example](../examples/82-private-interface-mapped-binaries/README.md).
Public wrappers, remote or raw archives in a mixed wrapper, and mixed iOS
wrappers remain unsupported. Existing local macOS XCFrameworks can also be
detected automatically through the same proven wrapper tree.

#### Existing local iOS XCFrameworks

On Apple Silicon with Xcode, a named local `binaryTarget` mapping can also
target one iOS destination. Configure CMake with `-DCMAKE_SYSTEM_NAME=iOS`,
`-DCMAKE_OSX_ARCHITECTURES=arm64`, an explicit
`-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0` (or the deployment target required by
your project), and `-DCMAKE_OSX_SYSROOT=iphoneos` or `iphonesimulator`.

Use ordinary static source targets and one direct `PRIVATE` or `PUBLIC`
link from a source target to a `STATIC IMPORTED` CMake target. A `PRIVATE`
binary link remains an implementation dependency. For a `PUBLIC` binary
link, the converter requires matching evaluated CMake compile and link
dependencies before it propagates the selected slice's header path.
With `--export-dependency-headers`, an upper source target can also
expose a lower source target's supported C headers, including headers
that use the binary's C or C++ API over a proven `PUBLIC` dependency path.
The native iOS C++ consumer regression uses pinned pugixml.
Set the imported target's `IMPORTED_LOCATION` to the actual static archive,
or to the XCFramework directory when CMake resolves it to a concrete static
archive for the selected configuration. For example, a Release configuration
may use `IMPORTED_LOCATION_RELEASE` to name the directory. Keep the entry in
`--package-map` when using explicit mapping. A direct folder import also supports
[automatic reuse without a map](#infer-a-local-xcframework-without-a-package-map).
The selected XCFramework slice must ship `Headers/module.modulemap`. The
converter checks the archive's platform, architecture, minimum version and
byte-for-byte identity with the selected slice. It emits the local
`.binaryTarget` and the SwiftPM iOS deployment minimum. The existing bundle
is preserved; only the configured destination is verified by that conversion.
Run conversion for each destination you need to verify.

With `--forward-private-interfaces`, an ordinary static source library may
instead link one project-owned `INTERFACE` wrapper `PRIVATE`. That wrapper
must forward exactly one named local `STATIC IMPORTED` target with explicit
include directories for the selected slice's `Headers`. The archive and
module map checks above still apply. SwiftPM links the binary target directly;
no SwiftPM target is emitted for the wrapper.

This mode does not package a new XCFramework. Raw archive mappings, remote
binary targets, custom toolchains, other wrapper shapes (including `PUBLIC`
wrappers), and resource or generated-source staging are not supported.

To emit a remote binary target on macOS, add `url` (an HTTPS ZIP URL), `checksum`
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

On macOS arm64, add an explicit `archiveHeaders` directory to a local
`file:` mapping to create the XCFramework while staging the package. The
archive and header directory are relative to the project root. For example:

```json
{
  "file:Prebuilt/libMath.a": {
    "binaryTarget": {
      "path": "Vendor/Math.xcframework",
      "archiveHeaders": "Prebuilt/MathHeaders"
    }
  }
}
```

Use `--stage-dir` with `--package-map`. CMake must link this archive directly
and use the named directory as a private include root. The directory must
contain its own `module.modulemap`. The archive must already be a thin macOS
arm64 archive; this does not modify Mach-O records or create iOS slices.
Xcode is required. Existing XCFrameworks are not overwritten. With
`--print-manifest`, the bundle is validated and created only in the disposable
preview directory.

Internal library names normalize hyphens to underscores. Distinct CMake targets
that normalize to the same SwiftPM name still fail.

## Infer a local XCFramework without a package map

A bare staged conversion (`cmake2spm PROJECT --stage-dir OUTPUT`) also
infers the XCFramework mode for independent local static source products
on native arm64 macOS when CMake already declares the deployment target
and every archive dependency is a proven direct PRIVATE named STATIC
import with a canonical local archive and compatible Mach-O members.
Other inputs still require explicit conversion options. See
[the minimum invocation example](../examples/88-default-native-apple-archives/README.md).

Pass `--auto-xcframework` with `--stage-dir` (or `--print-manifest`) to opt in.

An explicitly selected ordinary static source library may combine a local
existing static XCFramework with a separately proven raw archive through
direct PRIVATE named imports. The existing bundle is preserved; cmake2spm
packages the raw archive into its own binary target. Module names and header
trees must not collide. This supports native arm64 macOS with an explicit
minimum or a single arm64 iOS device/Simulator destination. No package map
is required; combined device-and-Simulator generation, forwarded or PUBLIC
links, resources and generated inputs are not supported in this mixed mode.
See [the pinned pugixml and xxHash example](../examples/87-cxx-inferred-archive/variants/mixed-existing/README.md).

This experimental mode requires CMake 4.5+, Apple Silicon with Xcode to stage
the bundle, and a selected static source library with direct PRIVATE
imported static archives. Each bare archive must expose a canonical project-local archive for the
selected configuration. It can declare one public HEADERS file set or
one canonical project-local interface include directory containing only
headers, ordinary directories, and an optional root module map. For C
consumers only `.h` files are accepted; the Apple C++ case below also accepts
C++ header extensions. The converter uses the complete header tree rather
than guessing which files are public. The
[find_library example](../examples/28-find-library-native-archive/README.md)
shows this named imported-target pattern without a file set. A root-level
`UNKNOWN IMPORTED` target with a local static archive location is
also supported when expanded property writes in the ordinary CMake
configure prove the local archive location. No project inspection hook is
injected. Imports declaring configuration-specific locations are
accepted only when every declared location names the same static archive.
Different Debug/Release archives, configuration mappings, arbitrary link
inputs, and other usage requirements are not inferred.
Keep their module names, archive paths and public header roots distinct;
the converter creates a separate binary target for each archive. The archive's header root may contain an explicit
`module.modulemap` that names exactly those headers. If it is absent, an
ordinary C consumer with an explicit file set or complete include directory of C `.h` headers can infer
a simple module map when the imported target's unqualified name is a valid
C module identifier matching the archive filename (`libName.a` or `Name.a`).
For Apple XCFramework packaging, an exclusively C++ consumer with an
explicit CMake HEADERS file set or one canonical include directory containing
at least one `.hpp`, `.hh` or `.hxx` header can also infer a module map.
Its module declares `requires cplusplus` and lists every header. It requires
the same matching target/archive names and private compile/link proof.
Directory inference includes the entire header tree and rejects non-header
files, symlinks and ambiguous paths. Named `UNKNOWN IMPORTED` targets
using a proven `find_library()` result can use this path without a file set.
Mixed C/C++ consumers, ambiguous `.h`-only C++ inputs and the Linux
artifact-bundle path do not infer C++ module maps.
An existing module map is never overwritten. See
[example 87](../examples/87-cxx-inferred-archive/README.md) and its
[find_library variant](../examples/87-cxx-inferred-archive/variants/find-library/README.md). The converter copies only the declared
headers into the bundle, without rewriting the archive, and uses the
module name for the local SwiftPM binary target.

The following command assumes `Wrapper` privately links a local imported library
with those declarations. No user-authored mapping JSON is needed.

```sh
cmake2spm . Wrapper --headers include --auto-xcframework --stage-dir ../Wrapper-SwiftPM
```

For a single iOS device slice, select the iOS SDK and deployment target when
configuring the CMake project:

```sh
CMAKE_GENERATOR=Ninja cmake2spm . Wrapper --headers include --auto-xcframework \
  --stage-dir ../Wrapper-iOS \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
```

Use `iphonesimulator` instead of `iphoneos` with an archive already built for
arm64 iOS Simulator. That command produces one slice. The converter checks
the SDK and architecture that CMake used, verifies the archive's platform and
minimum OS, and emits the CMake deployment minimum in `Package.swift`. This
iOS mode supports one static source target and its direct imported static archives;
custom toolchains and extra source targets are not supported.

For an existing local iOS XCFramework, use the same single-SDK command. If
CMake resolves a direct named `STATIC IMPORTED` target to an archive inside one
project-local XCFramework, the converter reuses that bundle rather than creating
another one. The selected slice must supply `Headers/module.modulemap`, and the
archive, SDK, architecture and include path must all match. The bare archive's
CMake HEADERS file set is not required for reuse. The converter preserves all
existing slices; this invocation verifies only the configured destination.

For multiple static library products, name the CMake targets and omit
`--headers` so each product's public include directory is inferred:

```sh
CMAKE_GENERATOR=Ninja cmake2spm . Reader Writer --auto-xcframework \
  --stage-dir ../SDK-iOS \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
```

If two products directly link the same named local import, the manifest uses
one SwiftPM binary target. If different products directly link different local
XCFrameworks, each bundle gets its own binary target, and only the source
targets that need it depend on it. A static product can directly link multiple
existing bundles if every imported static library resolves to a verified local
XCFramework. Bundle paths and module names must not collide, including when
compared without regard to case. This mode does not pack bare archives or mix
them with existing bundles.

A selected product can also use a binary through an ordinary static library
in the same CMake source tree. For example, if `Reader` privately links
`ReaderCore` and only `ReaderCore` directly links a named local XCFramework,
SwiftPM preserves `Reader → ReaderCore → binaryTarget`. For this pattern, use
an imported target whose location is the selected slice's static archive and
whose include directory is that slice's `Headers` directory, or the
XCFramework directory itself. For a folder import, a generated search path
is accepted only when its exact SDK slice was already verified in the
dependency and the same include flag appears unambiguously in CMake's
evaluated command. This inference does not export C++ headers from the
dependency or replace INTERFACE forwarding.

For one explicitly selected static library, add `--export-dependency-headers`
when its public headers include headers from a `PUBLIC` source dependency.
With `--auto-xcframework`, this supports an existing local iOS XCFramework or
an existing local arm64 macOS static XCFramework with an explicit deployment
minimum, and preserves the CMake `PUBLIC` chain to the binary's Clang module.
For macOS, the import must resolve to the selected static archive inside the
bundle and ship a module map. The local static C++ source chain can expose
the binary's C API through public C++ headers; see [example 83](../examples/83-public-binary-source-graph/README.md). It does
not package bare archives or infer public headers without the explicit option.
The input XCFramework must expose a Clang module that is valid in the consumer’s
C++ language mode. The converter does not rewrite an incompatible vendor header
or change its language linkage. For example, C++ standard-header module imports
inside `extern "C"` may require an upstream header fix before packaging.

For a single selected static library that links an in-tree `INTERFACE`
wrapper privately, combine `--auto-xcframework` with
`--forward-private-interfaces`. A wrapper that forwards one named imported
static library can be replaced by the corresponding local iOS
`binaryTarget`. The import must expose the selected archive's
`Headers` directory explicitly. Public wrappers, bare archives, and
additional usage requirements remain unsupported in this mode.

For an explicitly selected static source library on macOS, a flat or nested
`PRIVATE INTERFACE` forwarding wrapper can also reuse named existing local
arm64 static XCFramework imports without a JSON map. Combine
`--auto-xcframework --forward-private-interfaces` with an explicit macOS
minimum (or a proven CMake deployment target). Each import must actually
link the archive inside the bundle and have a matching slice with a module
map. The converter validates the Mach-O platform, arm64 and minimum version,
and preserves the existing binary bytes. Ordinary static source leaves can
be forwarded alongside the imports (see [example 82](../examples/82-private-interface-mapped-binaries/README.md)).
For one explicitly selected macOS static source product, combine
`--export-dependency-headers` with `--forward-private-interfaces` when a PUBLIC
source chain also uses a distinct local XCFramework and the selected target
privately links a proven forwarding wrapper. Both binary discovery routes are
checked independently; collisions across them are rejected. See the combined
[example 83 variant](../examples/83-public-binary-source-graph/README.md#combine-the-public-graph-and-private-forwarding).

Nested project-owned wrappers must have direct named links, no additional
usage requirements and no repeated or cyclic forwarding. No bare archives,
remote mappings or mixed iOS wrappers are inferred by this mode.

For one explicitly selected static library, an existing local **versioned macOS** dynamic
XCFramework can also be reused. Use `--stage-dir` (not `--print-manifest`),
an explicit `CMAKE_OSX_DEPLOYMENT_TARGET`, and the Apple Silicon Xcode toolchain.
The CMake target must directly link one named `PRIVATE` imported `SHARED`
dependency. The evaluated `.framework` path and implicit framework search path
must match the staged bundle. The bundle must contain just the arm64 macOS slice
and one verified framework version with the standard relative aliases and a
module map. The generated manifest references the existing bundle as a local
`binaryTarget`; it does not repack, rewrite, or sign the executable.

```sh
CMAKE_GENERATOR=Ninja cmake2spm . Wrapper --auto-xcframework \
  --stage-dir ../Wrapper-SwiftPM -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
```

Only the selected bundle's verified aliases are copied. Other source symlinks,
bare dynamic libraries, transitive or `PUBLIC` dynamic imports, multiple slices
or framework versions, and application embedding are out of scope.

For one explicitly selected static library with an existing local iOS
XCFramework, or an arm64 macOS static XCFramework in the proven PUBLIC
source graph or PRIVATE INTERFACE forwarding modes, use `--resource` or
`--resource-dir` to add project resources. The macOS PUBLIC graph and
PRIVATE forwarding may be combined; see [example 83](../examples/83-public-binary-source-graph/README.md#add-runtime-resources).
They are published in a separate SwiftPM product, `<Module>Resources`.
Files inside a mapped XCFramework must not be copied as resources.
Use `--configured-resource FILE` to include an existing regular output
from CMake configure, named relative to CMake’s build directory. This
does not run a build-time generator. Packing bare archives is not
enabled with resources.

For one named local static CMake library with a direct `PRIVATE` imported
`SHARED` dependency, this mode can also reuse an existing dynamic iOS
XCFramework. The bundle must have one thin arm64 device slice and one thin
arm64 Simulator slice, each a flat framework. The converter verifies the
CMake-selected framework and search path, platform and minimum version,
and relocatable install name. This first mode does not support additional
binary dependencies, bare dylibs, automatic product selection, resource
staging, or embedding a framework into an app. The existing bundle is copied
unchanged and SwiftPM receives a local `.binaryTarget`.

A selected static library can also use `--prebuilt-header UTILITY=HEADER`
when reusing an existing local iOS XCFramework, or a verified static arm64
macOS XCFramework through a PUBLIC C++ source graph or PRIVATE
INTERFACE forwarding (see [example 83](../examples/83-public-binary-source-graph/README.md#add-a-prebuilt-utility-header)). The header must already
be in the source tree and in the utility's direct consumer's include
paths. cmake2spm verifies the order-only dependency and does not run the
utility. The same selected library may use `--resource` or `--resource-dir`
to add runtime data to the separate `<Module>Resources` product. The files
must be distinct from headers and binary artifacts. In a proven static macOS
PUBLIC/PRIVATE graph, explicitly selected configure-generated headers can
also satisfy a named utility dependency via `--generated-header` together
with `--prebuilt-header`; the matching build-relative header must be staged
outside all XCFrameworks. In a selected macOS or iOS static graph with
`--export-dependency-headers`, a missing source header named by
`--prebuilt-header UTILITY=HEADER` can instead be staged directly when the
root configure trace proves that exact private build output and its sole
owner. No duplicate `--generated-header` is needed, and the utility is
not executed. The same proof is available for a local static leaf reached through
a PRIVATE INTERFACE wrapper in an existing macOS or iOS XCFramework graph.
See [example 83](../examples/83-public-binary-source-graph/README.md#explicit-utility-dependencies-on-both-source-owners).
An ordinary private configure-generated header
explicitly listed in the owning CMake target's sources, with no utility
edge, can instead be inferred along a proven PUBLIC or PRIVATE static
source chain, including a local source leaf forwarded by a proven
PRIVATE INTERFACE wrapper tree, without either generated-header option.
A root-level `configure_file` output can also be inferred without
`target_sources` when the configure trace proves its single owner and no
competing producer. See [the unlisted-header variant](../examples/83-public-binary-source-graph/README.md#infer-unlisted-root-configured-headers).
An existing local static iOS XCFramework in a single selected ordinary
source graph with `--export-dependency-headers` can also reuse proven private
configure-generated headers and resources. Configure for one arm64 Apple
destination at a time; explicit generated-header arguments must exactly
match the inferred inputs. An explicitly named utility header may instead
use the configure-trace proof above when every declared utility header is
inferred. The selected graph may also contain proven PRIVATE INTERFACE
forwarding with a local source leaf whose only build dependencies are declared
order-only utilities with proven private configure outputs. Dynamic frameworks
remain outside this iOS mode.
See [example 84](../examples/84-ios-configured-header-graph/README.md).
Automatic repackaging of bare archives is not supported in these modes.

A selected iOS source library can also flatten a flat or nested PRIVATE INTERFACE
wrapper tree with distinct local static source leaves and named local static
XCFramework leaves using `--auto-xcframework --forward-private-interfaces`.
Each imported archive must match the configured arm64 iOS device or Simulator
slice and its evaluated header directory. The source leaves remain separate
SwiftPM targets; the wrappers are not emitted. Repeated or cyclic wrappers,
transitive source leaves, PUBLIC forwarding, raw/remote mappings, and generated
sources are outside this mode. See [example 85](../examples/85-ios-private-interface-forwarding/README.md).
With `--export-dependency-headers`, a separate proven PUBLIC source chain
can coexist with the selected library's PRIVATE wrapper tree, each static
XCFramework import independently validated. See [example 86](../examples/86-ios-public-private-source-graph/README.md).
A proven configure-generated private header in a forwarded local source leaf
can be staged automatically with `--export-dependency-headers`, including
when runtime resources are present. A named utility for that leaf can instead
be handled with `--prebuilt-header UTILITY=HEADER` when the root configure trace
proves the output and its unique owner; no custom target runs. See [the configured-header variant](../examples/86-ios-public-private-source-graph/variants/configured-header/README.md).
Explicit local resources and configure-produced runtime data can be staged
in the separate Resources product with the same static graph; binary and
compiled-source overlaps are rejected. See [the resource variant](../examples/86-ios-public-private-source-graph/variants/resources/README.md).

For example, when `Wrapper` already links a local iOS XCFramework:

```sh
cmake2spm . Wrapper --auto-xcframework \
  --prebuilt-header wrapper-definitions=definitions/version.h \
  --resource-dir assets --stage-dir ../WrapperSPM \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
```

One public include directory can be inferred from the CMake target;
use `--headers DIR` to select it explicitly if the layout is ambiguous.
Use the project’s existing iOS configure options if they differ. This
example selects the device slice during conversion; it does not create or
modify the XCFramework.

Omit `Reader Writer` to discover the project-owned CMake libraries and
executables. With `--auto-xcframework`, this currently requires every
discovered product to be an ordinary static library and at least one to
directly or through its in-tree static dependency use an existing iOS bundle. Unsupported products are reported,
not skipped; name the supported targets explicitly to convert a subset.

To put both arm64 slices in each inferred XCFramework, add `--ios-device-and-simulator`
instead of passing `CMAKE_SYSTEM_NAME`, `CMAKE_OSX_SYSROOT`, or
`CMAKE_OSX_ARCHITECTURES`:

```sh
CMAKE_GENERATOR=Ninja cmake2spm . Wrapper --headers include --auto-xcframework \
  --ios-device-and-simulator --stage-dir ../Wrapper-iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
```

CMake configures twice and must select an existing archive built for each SDK.
Each archive must have the same filename for both destinations. The two
configurations must produce matching sets of XCFramework names, identical
public headers and module maps for each pair, and identical manifests and
other staged files outside the XCFrameworks. If any pair differs or fails
validation, no package is published. The combined package has one
`.binaryTarget` per inferred archive; each XCFramework contains both slices.

A bare raw `find_library()` link does not establish which headers the archive
exports. Wrap its result in a named imported target with a verified
ordinary interface header root as above, or use the explicit package map
for raw links, remote, system, and unsupported imported libraries. This mode does not create missing iOS or Simulator slices.

## Pack static archives into an XCFramework

Use the explicit `xcframework` subcommand to bundle already-built thin
arm64 static archives. Supply a platform, archive and public header
directory for each slice. On macOS, Xcode is required for `--create`.

```sh
cmake2spm xcframework --create ./Math.xcframework \
  macos ./build/macos/libMath.a ./include \
  ios ./build/ios/libMath.a ./include \
  ios-simulator ./build/simulator/libMath.a ./include
```

Each header directory must already contain a root `module.modulemap`;
archives must share a filename and each object must match the platform
declared on the command line. Use `--check` instead of `--create` to
validate inputs without writing a bundle. Existing destinations are never
overwritten. The command does not build sources, thin archives, generate
module maps, or create a remote ZIP. It does not generate `Package.swift`.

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

You can also omit target names with `--auto-fetchcontent` or
`--fetchcontent-source NAME=DIR` for independent project-owned static library
products using verified direct PRIVATE links to fetched source targets.
The latter takes existing local source directories and keeps CMake's replay
offline, rather than downloading the sources again. Fetched targets remain internal, not separate
products. Each acquired source must be reached by at least one selected
product; shared dependencies are emitted once. PUBLIC fetched links remain
unsupported. Most interlinks between project-owned libraries are rejected
except for the proven local C case below. See the
[multiple-product cJSON example](../examples/09-multiple-fetchcontent/README.md)
and the [C++20 pugixml example](../examples/10-multiple-fetchcontent-cpp/README.md).
CMake 4.5 can introduce a standard library module dependency for C++20 and
newer sources when module scanning is enabled. C++ language modules are
not converted; for projects confirmed to use ordinary headers and no C++
module imports, pass `-DCMAKE_CXX_SCAN_FOR_MODULES=OFF` explicitly. This
option is not inferred automatically.

For a narrow staged or preview conversion of supported static source-library
products, the converter can also discover pinned HTTPS FetchContent source
archives or commit-pinned HTTPS Git dependencies without an acquisition flag. It evaluates the normal CMake graph,
observes actual pinned source acquisition in a separate configuration, and
requires the offline replay to preserve the source files and evaluated graph.
It does not select a different installed package, infer compiler flag
omissions, or automatically handle custom providers, external/generated inputs
or C++ language modules. This subset accepts ordinary project options,
selected CMake language/build settings, and explicitly requested compiler-flag omissions. It does not infer
automatic acquisition with conflicting toolchain, project-hook, or FetchContent
overrides. See the [automatic FetchContent example](../examples/11-automatic-fetchcontent/README.md)
and [configured C/C++ example](../examples/12-configured-fetchcontent/README.md).

Selected static C or C++ libraries may form an acyclic graph of PUBLIC
links while fetched compiled source dependencies remain PRIVATE.
The evaluated public include roots must match the ordered transitive
closure of proven direct CMake links. Shared dependencies are visited once.
Public header roots must be disjoint and relative header names must not
collide. A C++ closure must use the same explicit ISO C++17 or C++20
standard in every local compilation group. Exported compiler settings,
mixed C/C++ local closures and local PRIVATE links are not inferred by
this mode. A nonleaf may additionally link a verified fetched static
library privately: its ordinary include directories must be actual
public include roots of that fetched target, with the exact direct
PRIVATE link provenance and CMake include order. System, generated,
manual, inherited fetched include roots or collisions with local public
headers remain unsupported in this mixed case. The selected libraries
remain separate SwiftPM products. See the
[direct local PUBLIC link](../examples/17-public-source-fetchcontent/README.md),
[C dependency diamond](../examples/18-public-fetchcontent-diamond/README.md)
[C++17/C++20 dependency diamond](../examples/19-public-fetchcontent-cpp/README.md),
and [mixed local PUBLIC and direct PRIVATE fetched links](../examples/20-mixed-public-fetchcontent-cpp/README.md)
examples.

Pinned source dependencies may use a canonical relative CMake
`SOURCE_SUBDIR` for static targets declared in that subdirectory or a nested
source directory whose binary-directory suffix corresponds exactly. The converter keeps the source root separate from the
evaluated CMake source location and verifies both. An existing local source
checkout without a root CMakeLists.txt can use the actual evaluated
subdirectory when the dependency's build root is proven. See the
[xxHash SOURCE_SUBDIR example](../examples/13-fetchcontent-source-subdir/README.md).
See the [nested local source example](../examples/14-nested-fetchcontent-source-subdir/README.md).
Arbitrary custom source and build directories remain unsupported. A source
checkout may contain multiple compiled static targets when their CMake entry
root is the same, compiled sources are disjoint, and every target is reached
through verified links. Generated header ownership remains restricted to one
compiled target per source. See the
[multiple-target fetched source example](../examples/21-multiple-targets-fetchcontent/README.md)
and the [real GoogleMock/GoogleTest example](../examples/22-multiple-targets-gmock/README.md).

For independently selected static-library products, an explicit
`--treat-fetched-system-includes-as-normal` option can turn SYSTEM include
roots from a proven direct PRIVATE fetched source dependency into ordinary
SwiftPM header search paths. Multiple compiled targets in the same fetched
source may publish the identical canonical SYSTEM directory. A compiled
fetched target may also explicitly declare that directory inside the same
verified snapshot when a directly linked peer publishes the identical root.
The converter verifies the source-local CMake include command and matching
SYSTEM root rather than inferring arbitrary include paths. It does not
preserve SYSTEM-specific diagnostics or lookup relative to toolchain
system include paths, so it is not inferred without opt-in. External or
ambiguous include provenance and reordered system and ordinary include
lists remain rejected. See the [GoogleTest example](../examples/15-fetched-system-includes/README.md)
and [GoogleMock + GoogleTest example](../examples/22-multiple-targets-gmock/README.md).

An executable can use the same acquisition mode with
`--executable --private-interfaces`. The executable or one directly linked
project-owned static library can privately use a single proven header-only
INTERFACE target from one fetched source. The fetched include directory
becomes a compiler search path on that consumer, not a separately compiled
SwiftPM target. The local library cannot link another compiled library or export
compile settings in this mode. See
[cmake2spm's own manifest regeneration](getting-started.md#build-cmake2spm-itself-with-swiftpm)
for a complete example.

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
commit IDs and checks the checkout's origin, revision, root, non-shallow
history, and unchanged tree before copying sources without Git metadata.
In the supported normal resolution mode, it independently verifies both
configured checkouts against the observed commit and compares the entire
nonmetadata source tree and evaluated graph with the offline replay.
See the [normal pinned Git example](../examples/23-normal-pinned-git/README.md)
and [pinned Git with SOURCE_SUBDIR](../examples/24-normal-git-source-subdir/README.md).
SwiftPM does not clone the repository or run CMake when it builds the
staged package.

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

### Use an existing snapshot instead

If the dependency does not have a Swift package, the experimental
`--fetchcontent-source NAME=DIR` mode converts locally supplied
FetchContent static source dependencies into internal targets of the same
SwiftPM package as its parent:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --stage-dir MyPackage \
  --fetchcontent-source my_dependency=vendor/my_dependency \
  --fetchcontent-source another_dependency=vendor/another_dependency
```

`NAME` is the content name from `FetchContent_Declare`; `DIR` is a directory
under the original package root. Place the pinned source snapshot there first
and verify its version or checksum. Repeat the flag with distinct
case-insensitive names and distinct source directories as needed. During conversion, the tool passes the
staged directory to CMake as its local FetchContent override and requests
disconnected population. It does **not** download, resolve, or verify the
snapshot against the declaration. It validates that the selected static
library reaches at least one static target per supplied source, using verified CMake
link edges and matching source and standard FetchContent build directories.
Each target's source files must remain separate. No dependency `Package.swift`
or second package repository is needed. Executable conversion and
`--fetch-generated-header` still require exactly one source snapshot.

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

For one ordinary static C product in a staged conversion or preview,
cmake2spm can automatically link the native toolchain's zlib when
CMake's own `FindZLIB` module resolves `ZLIB::ZLIB` as a direct PRIVATE
dependency. Other direct native linker entries may be `m` and, on Linux,
`dl`; the link order must be preserved:

```sh
./build/cmake2spm MyProject --stage-dir MyPackage
```

An unused imported target created by FindZLIB does not trigger an automatic
probe or introduce a linker setting; raw library path links remain subject to
the normal link conversion rules. The actual evaluated CMake configuration must prove the native library,
header directory and unchanged imported usage requirements. All provided
imported configurations must identify the same native library. Alternate
toolchains, custom archives, PUBLIC links and forwarding are rejected
rather than silently mapped. See [native zlib](../examples/25-native-zlib/README.md)
and the [unmodified libspng example](../examples/26-libspng/README.md),
which links both zlib and the system math library.

### Native Linux literal library path

A static target can also use a literal absolute native `libz.so` link in
ordinary staged conversion. The converter checks its direct evaluated link
and static link interface, native C or C++ compiler search directories, the
canonical shared object, architecture and implicit native header directory.
It emits `.linkedLibrary("z", .when(platforms: [.linux]))`, not a machine-specific path.
An alternate library location or copied file, incompatible ELF, custom
SDK/search path, unproven link relationship, or non-Linux destination is
rejected. A literal path is not treated as a named imported target and does
not bypass the existing named FindZLIB proof. See
[example 90](../examples/90-native-linux-raw-zlib/README.md).

For explicit single-target conversion, retain the existing opt-in
`--system-zlib` behavior:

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

## Link system SQLite3

For a standalone static C library that uses `find_package(SQLite3)` and
links the imported target privately, opt in to the destination's system
SQLite3 library:

```sh
./build/cmake2spm MyProject MyLibrary --headers include --system-sqlite3
```

The generated target links `sqlite3` using the destination toolchain. Install
the SQLite3 development files (for example, `libsqlite3-dev` on Ubuntu), or
use the selected macOS SDK. If CMake prefers a separate SQLite installation
on macOS, select the SDK header directory and library with
`SQLite3_INCLUDE_DIR` and `SQLite3_LIBRARY` when converting.

This option requires a direct, private dependency from CMake's
`FindSQLite3` module. The converter checks CMake's evaluated library location
and include directory. It does not replace a vendored library, custom
SQLite build, or static SQLite archive. The generated package does not bundle
SQLite or pin its version; test it with the SQLite version on each destination.

## Direct math and dynamic-loader links

Direct CMake library entries `m` and `-lm` both become `.linkedLibrary("m")`. On Linux, `dl` and `-ldl` likewise become `.linkedLibrary("dl")`. This does not enable arbitrary `-l` entries or linker options.

## Package a prebuilt Linux archive as an artifact bundle

With SwiftPM 6.2+, a C ABI static library may be distributed as a local
`staticLibrary` artifact bundle. On Linux, package an already-built archive:

```sh
cmake2spm artifactbundle --create Math.artifactbundle x86_64-unknown-linux-gnu \
  libmath.a include 1.0.0 LICENSE
```

The headers must include an explicit `module.modulemap` declaring the same
module as the output (here `Math`) and listing the supplied headers. The
optional last argument copies the library's license into the bundle. The
command never overwrites an existing bundle or modifies the archive. It
currently accepts indexed GNU archives containing ordinary ELF64 relocatable
objects for `x86_64-unknown-linux-gnu` or `aarch64-unknown-linux-gnu`.

Add `.binaryTarget(name: "Math", path: "Math.artifactbundle")` to the package
manifest and depend on that target where it is needed. This command does not
generate or modify `Package.swift`. The supplied triple is a declaration:
the converter verifies the object architecture, not libc versions, linking
requirements, or the runtime compatibility of a library. It does not make
a library built for one platform usable on another.


### Implicit native C++ link libraries (experimental)

`--preserve-native-link-libraries` uses the evaluated CMake File API
toolchain for staged or preview conversion of ordinary static source
libraries, including resolved FetchContent source dependencies. Its initial
translation is the standard GNU/Linux C++ driver's implicit `libm`, emitted
as `.linkedLibrary("m", .when(platforms: [.linux]))` on compiled C++ targets
unless an existing link setting already provides it. This avoids requiring
Swift or C consumers of a C++ library to supply math linkage manually.
The converter validates the native GNU/Linux architecture and actual
implicit library search directories, and does not replace a custom
toolchain, sysroot, or non-system math library. Other implicit libraries
are not inferred. On Apple hosts no Linux math library is added.

See [the native math example](../examples/31-native-implicit-link-libraries/README.md).

### Infer a local Linux artifact bundle

For one staged native GNU/Linux static CMake library, you can generate the
bundle and its `binaryTarget` together without a package map:

```sh
cmake2spm . Wrapper --headers include \
  --auto-artifactbundle x86_64-unknown-linux-gnu --artifact-version 1.2.3 \
  --stage-dir ../Wrapper-SwiftPM
```

Use CMake 4.5 or newer. The converter uses the archive CMake selected for the
configured build type. The selected source target may directly link one or more
project-local `IMPORTED STATIC` libraries as `PRIVATE`, each with a public
`HEADERS` file set or a verified complete C interface include directory,
and matching module map (explicit or safely generated
for the ordinary C case described above). Archive
paths, module names and header roots must be distinct; headers cannot shadow
one another across the selected roots. The converter preserves CMake link
order and emits a separate binary target for each archive. See the
[multiple archive example](../examples/27-multiple-inferred-archives/README.md).

For native Linux or Apple destinations, omit the target name and header
option to discover independent static source products, or specify multiple
target names. On Apple Silicon, `--ios-device-and-simulator` can produce
both verified iOS slices for each deduplicated binary target when the
evaluated product graphs and staged package inputs agree. Each selected
product must declare its own PUBLIC include directory; imported archives
must be proven direct PRIVATE links. One archive imported under the same
CMake target and used by several products becomes a single shared binary
target. A product with no dependencies may be selected alongside them.
Source-to-source links, public imports and mixed binary mapping modes are
not yet supported in this mode. See the [independent binary products
example](../examples/29-independent-binary-products/README.md).
It stages
only the declared public headers for the artifact and preserves the archive's
bytes. `--print-manifest` checks in a disposable copy and writes only the
manifest to stdout.

Supply the archive version and the native GNU/Linux triple explicitly
(`x86_64-unknown-linux-gnu` or `aarch64-unknown-linux-gnu`). The generated
manifest requires Swift 6.2 or newer. ELF architecture does not establish
libc version, C++ runtime dependencies, or ABI compatibility; the publisher
must verify those against the intended destination. Cross-compilation,
musl, dynamic libraries, and combining Apple and Linux binaries are outside
this mode. Other package types retain their existing Swift tools version.
