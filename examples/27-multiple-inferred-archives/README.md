# Infer multiple imported static archives

`ArchiveSDK` directly links two PRIVATE CMake imported static libraries,
`Dependency::Second` followed by `Dependency::First`. Both are declared
by their own `HEADERS` file set and module map, with separate headers and
binary paths. No user-authored mapping JSON is needed.

## Linux artifact bundles

Use native GNU/Linux, CMake 4.5+, Swift 6.2+, and `cc` and `ar`:

```sh
work="$(mktemp -d)"
cp -R examples/27-multiple-inferred-archives/SDK "$work/input"
python3 examples/27-multiple-inferred-archives/prepare.py "$work/input"
./build/cmake2spm "$work/input" ArchiveSDK --headers include \
  --auto-artifactbundle "$(uname -m)-unknown-linux-gnu" --artifact-version 1.2.3 \
  --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/27-multiple-inferred-archives/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated Linux manifest](../generated/multiple-inferred-linux-archives/Package.swift)
contains separate binary targets First and Second and preserves Second
then First in the source target's dependencies. The archives generated
for this synthetic example are genuine native prebuilt archives, not
committed files; only declared public headers and the module map are
packaged. Both consumers expect 42. The converter rejects colliding
module names, archive paths and overlapping or shadowed header roots.
As with other native artifacts, the supplied triple and version do not
establish runtime or ABI compatibility.

```sh
python3 tests/verify-examples.py --case multiple-inferred-linux-archives --check-snapshots
```


## Generate missing module maps

The same CMake file sets also allow module maps to be inferred automatically
when the source does not already contain them. For a fresh Linux input:

```sh
work="$(mktemp -d)"
cp -R examples/27-multiple-inferred-archives/SDK "$work/input"
python3 examples/27-multiple-inferred-archives/prepare.py "$work/input"
rm "$work/input/Vendor/First/headers/module.modulemap"    "$work/input/Vendor/Second/headers/module.modulemap"
./build/cmake2spm "$work/input" ArchiveSDK --headers include   --auto-artifactbundle "$(uname -m)-unknown-linux-gnu" --artifact-version 1.2.3   --stage-dir "$work/staged"
cp -R examples/27-multiple-inferred-archives/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
```

The [generated manifest](../generated/multiple-inferred-linux-generated-maps/Package.swift)
is unchanged. The actual generated [First module map](../generated/multiple-inferred-linux-generated-maps/SwiftPMBinaryArtifacts/First.artifactbundle/include/module.modulemap)
and [Second module map](../generated/multiple-inferred-linux-generated-maps/SwiftPMBinaryArtifacts/Second.artifactbundle/include/module.modulemap)
enumerate exactly the two CMake file sets. The source tree is untouched;
an ambiguous module/archive name or C++ consumer still requires an explicit map.

```sh
python3 tests/verify-examples.py --case multiple-inferred-linux-generated-maps --check-snapshots
```

## macOS XCFrameworks

On Apple Silicon with Xcode, use the same CMake project and prepare native
arm64 macOS archives in a fresh input copy:

```sh
work="$(mktemp -d)"
cp -R examples/27-multiple-inferred-archives/SDK "$work/input"
python3 examples/27-multiple-inferred-archives/prepare.py "$work/input"
./build/cmake2spm "$work/input" ArchiveSDK --headers include \
  --auto-xcframework -DCMAKE_OSX_ARCHITECTURES=arm64 --stage-dir "$work/staged"
cp -R examples/27-multiple-inferred-archives/Consumer "$work/"
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

Each binary target points at its own XCFramework instead of a Linux
artifact bundle. The Apple CI fixture compares CMake's selected archive
bytes to the packaged slice and builds both independent consumers.

## iOS device and Simulator

To prepare both slices, the example deliberately creates four different
Mach-O archives. CMake selects the corresponding archive for each SDK.
The converter must not synthesize missing slices or rewrite their platforms.

```sh
work="$(mktemp -d)"
cp -R examples/27-multiple-inferred-archives/SDK "$work/input"
python3 examples/27-multiple-inferred-archives/prepare.py "$work/input" --ios
CMAKE_GENERATOR=Ninja ./build/cmake2spm "$work/input" ArchiveSDK --headers include \
  --auto-xcframework --ios-device-and-simulator --stage-dir "$work/staged" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
cp -R examples/27-multiple-inferred-archives/Consumer "$work/"
swift build --package-path "$work/Consumer" --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" \
  --triple arm64-apple-ios16.0
swift build --package-path "$work/Consumer" --sdk "$(xcrun --sdk iphonesimulator --show-sdk-path)" \
  --triple arm64-apple-ios16.0-simulator
```

The Apple SDK CI fixture checks the two independently paired XCFrameworks,
verifies each archive and public header set, and requires both device and
Simulator links in Debug and Release. It also rejects the wrong slice and
a header mismatch in one pair without publishing a partial package.
