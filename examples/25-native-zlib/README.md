# Native zlib resolved by CMake

`ZlibSDK` is a static C library. Its public header exposes just one C
function; its implementation links the imported `ZLIB::ZLIB` target
privately using CMake's own `FindZLIB` module.

On Linux install the native zlib development package (for example,
`zlib1g-dev` on Ubuntu). On macOS use the standard Xcode macOS SDK.
CMake 4.5 or newer is required.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/25-native-zlib/SDK --stage-exclude Package.swift --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/25-native-zlib/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

If CMake on macOS prefers a different zlib installation, explicitly select
the native SDK when configuring (use a fresh staging directory):

```sh
sdk="$(xcrun --sdk macosx --show-sdk-path)"
work="$(mktemp -d)"
./build/cmake2spm examples/25-native-zlib/SDK --stage-exclude Package.swift --stage-dir "$work/staged" \
    "-DZLIB_INCLUDE_DIR=$sdk/usr/include" \
    "-DZLIB_LIBRARY_RELEASE=$sdk/usr/lib/libz.tbd"
cp -R examples/25-native-zlib/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated Package.swift](SDK/Package.swift) uses
`.linkedLibrary("z")` without machine-specific paths. The converter verifies
the native imported location, include path and direct PRIVATE dependency
from the actual CMake configuration. It does not silently substitute a
custom or Debug-only zlib archive; PUBLIC and forwarded imports remain
unsupported. The package links the destination's native zlib at build time;
it does not carry a zlib binary or pin its version. Both consumers perform
a round-trip compression/decompression and expect 42.

```sh
python3 tests/verify-examples.py --case native-zlib --check-snapshots
```

## Build the checked-in package

```sh
swift build --package-path examples/25-native-zlib/SDK
```
