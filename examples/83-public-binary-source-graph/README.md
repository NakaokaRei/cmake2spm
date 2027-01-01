# PUBLIC C++ source graph with an existing macOS XCFramework

`Top → Middle → Core → Number::Binary` comprises three static C++20 libraries
and one prebuilt static XCFramework. Each CMake source dependency is linked
`PUBLIC`, and its public headers include those of its dependency. The converter
preserves the original target graph, exports the public headers and their module
maps, and uses the existing binary without a JSON map or repackaging it.

On Apple Silicon with Xcode, CMake 4.5+ and SwiftPM:

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input"
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

The independent Swift consumer uses C++ interoperability and prints `ok` when
the result is 42. See [Package.swift](SDK/Package.swift) and the committed
[generated headers](SDK/SwiftPMHeaders/). The XCFramework itself is prepared
locally, not committed. The selected arm64 macOS archive, headers, module map,
and deployment minimum are checked before conversion.

```sh
python3 tests/verify-public-binary-graph.py
```

CI checks the generated files, the dependency graph, and rejection of invalid
binary inputs on macOS and Linux (Linux only inspects genuine Mach-O archives
and loads the manifest). On macOS it also builds and runs the independent Swift
consumer with CMake unavailable. The separate pinned xxHash v0.8.3 regression
uses this same C++ graph with the actual upstream binary and a C++-module-compatible
copy of the upstream header. xxHash 0.8.3 includes C standard headers inside
`extern "C"`, which Clang rejects when those headers are C++ modules; the test
prepares the input XCFramework by moving only those public API includes outside
the language-linkage block in C++ mode. cmake2spm preserves the prepared bundle
byte for byte and does not rewrite third-party headers.

## Combine the PUBLIC graph and PRIVATE forwarding

The optional variant adds a nested private INTERFACE wrapper to `Top`
with a separate existing `Side::Binary` XCFramework and ordinary `Offset`
static source library. The wrapper is flattened; the PUBLIC chain remains
unchanged and its headers remain visible to consumers. Both XCFrameworks are
verified independently and no JSON is needed.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/Consumer "$work/Consumer"
# The extra private libraries add 22 to the expected result.
sed 's/== 42/== 64/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

See the separately generated [Package.swift](variants/mixed-private/Package.swift)
and [header snapshots](variants/mixed-private/SwiftPMHeaders/). The same
regression runner verifies the variant against an explicit binary map and rejects
conflicting imports and wrappers with unsupported usage. The separate
`verify-inferred-xxhash.py` regression checks the real pinned xxHash composition
on macOS.

## Add runtime resources

The mixed PUBLIC/PRIVATE graph can also bundle both checked-in data and
data produced by CMake configure. The converter generates a separate
`TopResources` Swift product. The existing C++ and binary targets stay
unchanged; data is copied with its relative path, not compiled into them.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

See the [generated Package.swift](variants/mixed-resources/Package.swift),
[resource accessor](variants/mixed-resources/SwiftPMResources/Resources.swift)
and [data snapshot](variants/mixed-resources/SwiftPMResources/Data/).
Both builds must return `ok`: the C++ result and contents of both files
are verified by the Swift consumer. The runner also verifies byte-for-byte
snapshots, rejects resources inside either XCFramework, compiled sources
or missing configured data, and blocks CMake during SwiftPM builds.
Bare-archive packaging is not supported with these resource options.

## Add a prebuilt utility header

The lower-level `Core` library can also declare an order-only dependency
on a utility that refreshes a version header. Prepare the header before
conversion and identify it explicitly. The converter must verify that
`Core` directly depends on the utility and includes the prepared file;
it does not execute the utility. Here `core/definitions/version.h`
is a checked-in fixture, and the utility deliberately fails if executed.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_PREBUILT_HEADER=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --prebuilt-header core-definitions=core/definitions/version.h \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
sed 's/value == 64/value == 69/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

The [generated Package.swift](variants/mixed-prebuilt-resources/Package.swift)
adds the private header search path and compile definition to `Core` only,
while preserving the binary targets, exported C++ modules and resource
product. Run the same independent consumer after changing its
`precondition(value == 64)` to `precondition(value == 69)` to verify the
prepared header affects the compiled library. Both data files still contain
64. The regression checks the exact generated files, rejects undeclared
utilities, unrelated headers and selecting the prebuilt header as a resource,
and verifies the pinned xxHash graph in native macOS Debug and Release.

## Stage the header from CMake configure

The version header may instead be produced in CMake's build tree during
configure, while the order-only utility is still declared. The matching
`--generated-header` and `--prebuilt-header` options stage that file and
prove it is in the direct consumer's evaluated build include directory.
The utility is not executed. Headers cannot overwrite any XCFramework.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_CONFIGURED_HEADER=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --generated-header generated/version.h \
  --prebuilt-header core-definitions=generated/version.h \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
sed 's/value == 64/value == 71/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

See [Package.swift](variants/mixed-configured-header-resources/Package.swift)
and [the generated version header](variants/mixed-configured-header-resources/generated/version.h).
The private search path is relative to the staged package, so the CMake build
directory is not required. Both resources still contain 64. Missing headers,
undeclared utilities, aliases outside the original include and replacing
headers inside either binary bundle are rejected.

## Infer a configured header for an explicitly mapped utility

In the same `SAMPLE_CONFIGURED_HEADER=ON` variant, omit the redundant
`--generated-header generated/version.h` argument from the preceding command:

```sh
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_CONFIGURED_HEADER=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --prebuilt-header core-definitions=generated/version.h \
  --stage-dir "$work/inferred"
```

The explicitly declared mapping identifies the utility and expected header.
If that header is absent from the source tree, cmake2spm verifies the unique
root `configure_file` output and its direct private include owner, then stages
it at the same relative path. The utility is not executed. The resulting
[Package.swift](variants/mixed-configured-header-resources/Package.swift),
generated header and all resource snapshots match the explicit variant
byte for byte. Opaque or duplicate writes, custom commands or declared
byproducts, extra files, borrowed/public build includes and unproven utility
edges are rejected. The independent consumer can use the inferred staged
package in place of the original explicit one.

## Infer the configured header automatically

If the library lists the configure-generated header with
`target_sources(Core PRIVATE ".../generated/version.h")` and uses a direct
private build include, with no build utility dependency, the converter
can infer the file along the PUBLIC C++ dependency chain. It validates the
header's unique owner and exact include contents. There is no need to pass
`--generated-header` or `--prebuilt-header`. The existing binary, source
and resource validations still apply.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_AUTO_CONFIGURED_HEADER=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
sed 's/value == 64/value == 71/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

See [the generated manifest](variants/mixed-auto-configured-header-resources/Package.swift)
and [inferred header](variants/mixed-auto-configured-header-resources/generated/version.h).
The generated output matches the explicit configure-header variant; the
CMake utility is absent in this variant. Unproven unlisted, utility-owned,
shared, foreign-owner and public build headers remain unsupported.

## Infer headers for multiple source owners

In the mixed graph, the nested PRIVATE INTERFACE wrapper reaches the local
static source target `Offset` as well as the existing `Side.xcframework`.
Give Offset a different configured header and keep Core's original private
configured header. Each target lists only its own header with
`target_sources(... PRIVATE ...)` and has its own direct private include
directory. Both files are inferred without generated-header options; no
header directory is published or borrowed by another target.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_AUTO_CONFIGURED_HEADER=ON \
  -DSAMPLE_FORWARDED_CONFIGURED_HEADER=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
sed 's/value == 64/value == 74/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

Inspect [Package.swift](variants/mixed-auto-configured-header-owners/Package.swift),
[Core's version header](variants/mixed-auto-configured-header-owners/generated/version.h)
and [Offset's configured value](variants/mixed-auto-configured-header-owners/offset-generated/offset_config.h).
The Swift C++ consumer checks that both configured values affect the compiled
library. Runtime resources are unchanged. The regression also checks a direct
PRIVATE source link and rejects unproven unlisted, shared, foreign, public,
build-generated and extra files in a forwarded private build include.

### Explicit utility dependencies on both source owners

The same generated package can be produced from the graph when Core and Offset
have explicit order-only utility dependencies. In the command above replace
`-DSAMPLE_AUTO_CONFIGURED_HEADER=ON` with `-DSAMPLE_CONFIGURED_HEADER=ON` and add:

```sh
-DSAMPLE_FORWARDED_CONFIGURED_UTILITY=ON \
--prebuilt-header core-definitions=generated/version.h \
--prebuilt-header offset-definitions=offset-generated/offset_config.h
```

The root configure trace and direct dependency prove each private output. Neither
custom target is executed. The generated manifest, headers and resources match
[the existing two-owner snapshots](variants/mixed-auto-configured-header-owners/Package.swift)
exactly, including independent Debug and Release consumer tests.

## Infer unlisted root configured headers

CMake projects often use `configure_file` followed by
`target_include_directories(... PRIVATE ...)` without listing the
header in `target_sources`. In this variant, both Core and Offset
omit those source declarations. The converter uses the evaluated
root-level configure trace and exact include contents to prove each
file's single owner. It rejects multiple writes to the same output,
opaque file mutations, custom build rules, included project code,
or another target (including an unselected target) exposing that include.
A listed generated header remains supported in more complex layouts.

```sh
work="$(mktemp -d)"
cp -R examples/83-public-binary-source-graph/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/83-public-binary-source-graph/prepare.py "$work/input" --mixed-private
./build/cmake2spm "$work/input" Top --headers top/include \
  --export-dependency-headers --auto-xcframework --forward-private-interfaces \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_MIXED_PRIVATE=ON -DSAMPLE_RESOURCES=ON -DSAMPLE_AUTO_CONFIGURED_HEADER=ON \
  -DSAMPLE_FORWARDED_CONFIGURED_HEADER=ON -DSAMPLE_UNLISTED_CONFIGURED_HEADERS=ON \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/staged"
cp -R examples/83-public-binary-source-graph/ResourceConsumer "$work/Consumer"
sed 's/value == 64/value == 74/' "$work/Consumer/Sources/Smoke/main.swift" > "$work/main.swift"
mv "$work/main.swift" "$work/Consumer/Sources/Smoke/main.swift"
swift run --package-path "$work/Consumer" -c debug Smoke
swift run --package-path "$work/Consumer" -c release Smoke
```

The [generated Package.swift](variants/mixed-traced-configured-header-owners/Package.swift)
and both header snapshots are identical to the listed-header variant.
The CMake build directory and root configure trace are not needed to build
this staged Swift package.
