# Independent products sharing a prebuilt archive

This CMake project declares three static libraries:

- `One` privately links the `Vendor::number` imported archive.
- `Two` privately links that same archive plus `Vendor::bonus`.
- `Standalone` does not depend on either archive.

Both archives are found by CMake's `find_library` and declared as `UNKNOWN IMPORTED`.
Each source product publishes its own C headers; the archive headers are private
implementation dependencies. The generated package has three library products,
with one deduplicated binary target for `number` and another for `bonus`.
The converter verifies the evaluated imports and never rewrites the archive bytes.

Requires native GNU/Linux or Apple Silicon with Xcode, CMake 4.5 or newer,
a C compiler and archive tool, and Swift 6.2 or newer.

## Generate and use the Swift package

From the cmake2spm repository root:

```sh
work="$(mktemp -d)"
cp -R examples/29-independent-binary-products/SDK "$work/input"
python3 examples/29-independent-binary-products/prepare.py "$work/input"
./build/cmake2spm "$work/input" \
  --auto-artifactbundle "$(uname -m)-unknown-linux-gnu" --artifact-version 1.0.0 \
  --stage-dir "$work/staged"
cp -R examples/29-independent-binary-products/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The same automatic selection can be expressed explicitly as
`cmake2spm "$work/input" One Two Standalone ...` with the same options.
Selecting only `One Standalone` will omit `Two` and the unused `bonus` artifact.
The actual [Package.swift](../generated/independent-binary-products/Package.swift)
and both generated module maps
([number](../generated/independent-binary-products/SwiftPMBinaryArtifacts/number.artifactbundle/include/module.modulemap),
[bonus](../generated/independent-binary-products/SwiftPMBinaryArtifacts/bonus.artifactbundle/include/module.modulemap))
are checked by the example runner.

```sh
python3 tests/verify-examples.py --case independent-binary-products --check-snapshots
```

This tests combined Swift and C consumers in Debug and Release after removing
the input CMakeLists and original vendor archives from the staged package.
For Apple Silicon, prepare a native archive copy and use the equivalent
XCFramework conversion command:

```sh
work="$(mktemp -d)"
cp -R examples/29-independent-binary-products/SDK "$work/input"
python3 examples/29-independent-binary-products/prepare.py "$work/input" --sdk macosx
./build/cmake2spm "$work/input" --auto-xcframework \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  --stage-dir "$work/staged"
cp -R examples/29-independent-binary-products/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

For an iOS device or simulator, prepare the archives with `--sdk iphoneos`
or `--sdk iphonesimulator`, respectively, and pass
`-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=<sdk> -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0`
instead of the macOS deployment target. These are separate single-destination packages. For a single package
covering both iOS destinations, prepare both archive sets and let CMake
resolve the correct archive per SDK:

```sh
work="$(mktemp -d)"
cp -R examples/29-independent-binary-products/SDK "$work/input"
python3 examples/29-independent-binary-products/prepare.py "$work/input" --ios-pair
./build/cmake2spm "$work/input" --auto-xcframework --ios-device-and-simulator \
  -DEXAMPLE_IOS_PAIR=ON -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 --stage-dir "$work/staged"
```

Each of the two XCFrameworks contains a device and an arm64 Simulator
slice. Both configured product graphs and archive header sets must agree;
wrong-platform archives, differing headers, or different product graphs
are rejected, and no incomplete package is published. CI links both
consumers for each specified SDK.

The mode is limited to independent local static targets: source-to-source
dependencies and PUBLIC imported archive links are rejected. The native
artifact is not a cross-platform binary distribution.
