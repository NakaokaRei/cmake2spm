# Infer an archive from a CMake find_library import

This synthetic project mirrors a common SDK pattern: CMake's `find_library`
resolves a vendor-provided `libnumber.a`, then a named
`STATIC IMPORTED` target declares the vendor's ordinary interface include
directory. `FindArchiveSDK` links that target privately. The project has
neither a CMake HEADERS FILE_SET nor a preexisting module map.

The same example also models the `UNKNOWN IMPORTED` targets commonly
created by CMake Find modules. Add `-DEXAMPLE_UNKNOWN_IMPORT=ON` to the
conversion command to exercise that declaration. The converter examines
expanded target property writes in the ordinary configure because the File
API omits the archive artifact for this target type. It does not inject a
CMake project hook. A root-scope import with a
local archive location and ordinary C headers is required. Configured
imports are accepted only if Debug, Release and any other declared
locations all point to one archive. Configuration mappings, distinct
archives, additional usage requirements and shared libraries are not inferred.
The actual generated [Package.swift for the UNKNOWN variant](../generated/find-library-unknown-archive/Package.swift)
is identical to the STATIC variant. Use the following extra CMake options
to additionally exercise the configured UNKNOWN declaration:

```sh
-DEXAMPLE_UNKNOWN_IMPORT=ON -DEXAMPLE_CONFIGURED_IMPORT=ON \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE= -DCMAKE_C_FLAGS_DEBUG=
```

These are arguments to the conversion command below, not a separate shell
command. SwiftPM chooses its own optimization/debug settings. The actual
[configured variant Package.swift](../generated/find-library-configured-archive/Package.swift)
is also identical; CI compares the CMake Debug and Release previews.

The converter can infer the complete public C header tree, provided the
include root is canonical and project-local, contains only ordinary
`.h` files and directories (plus an optional explicit root module map),
and matches the direct evaluated link. It creates a module map named
`number` from the imported target and archive names. Mixed source directories,
symlinks, system paths, ambiguous roots and raw link paths without imported
target metadata remain unsupported.

## Linux

Requires native GNU/Linux, CMake 4.5+, SwiftPM with Swift 6.2+, and the
C compiler and archive tools.

```sh
work="$(mktemp -d)"
cp -R examples/28-find-library-native-archive/SDK "$work/input"
python3 examples/28-find-library-native-archive/prepare.py "$work/input"
./build/cmake2spm "$work/input" FindArchiveSDK --headers include \
  --auto-artifactbundle "$(uname -m)-unknown-linux-gnu" --artifact-version 1.0.0 \
  --stage-dir "$work/staged"
cp -R examples/28-find-library-native-archive/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The actual generated [Package.swift](../generated/find-library-native-archive/Package.swift)
and [module.modulemap](../generated/find-library-native-archive/SwiftPMBinaryArtifacts/number.artifactbundle/include/module.modulemap)
describe a binary target with the two nested public headers. The prebuilt
archive bytes are retained exactly. Both independent consumers expect 42.

## macOS

On Apple Silicon with Xcode, the same preparation script builds the native
arm64 archive. Use a fresh input copy, then package the library as an
XCFramework:

```sh
work="$(mktemp -d)"
cp -R examples/28-find-library-native-archive/SDK "$work/input"
python3 examples/28-find-library-native-archive/prepare.py "$work/input"
./build/cmake2spm "$work/input" FindArchiveSDK --headers include \
  --auto-xcframework -DCMAKE_OSX_ARCHITECTURES=arm64 --stage-dir "$work/staged"
cp -R examples/28-find-library-native-archive/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

```sh
python3 tests/verify-examples.py --case find-library-native-archive --check-snapshots
python3 tests/verify-examples.py --case find-library-unknown-archive --check-snapshots
python3 tests/verify-examples.py --case find-library-configured-archive --check-snapshots
```

The Linux example runner and the Apple XCFramework integration test check
the actual archive identity, generated headers/module map, and independent
SwiftPM consumers without CMake or the original vendor tree. Native ABI
compatibility still depends on the selected build destination.
