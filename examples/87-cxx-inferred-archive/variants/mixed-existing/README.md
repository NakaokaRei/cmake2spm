# Raw pugixml archive and an existing xxHash XCFramework

This variant prepares original pugixml 1.15 archives and an existing static
XCFramework from xxHash 0.8.3. Both upstream archives have pinned SHA-256
checksums; CMake resolves a raw archive using `find_library` and directly
links both named imports privately. The wrapper calls actual XML and hash
functions. cmake2spm preserves the xxHash bundle and creates a separate
pugixml XCFramework, without a package-map JSON.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
cp -R examples/87-cxx-inferred-archive/SDK "$work/input"
python3 examples/87-cxx-inferred-archive/variants/mixed-existing/prepare.py "$work/input"
export CMAKE_GENERATOR=Ninja
cmake2spm "$work/input" PugiArchive --headers include --auto-xcframework \
  --stage-dir "$work/staged" --macos-minimum 11.0 -DPUGI_FIND_LIBRARY=ON -DPUGI_MIXED_EXISTING=ON \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE=
cp -R examples/87-cxx-inferred-archive/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug CppSmoke
swift run --package-path "$work/Consumer" -c release SwiftSmoke
```

For a single iOS device or Simulator destination, use a fresh staging path
and remove `--macos-minimum 11.0`. Replace the macOS deployment option with `-DCMAKE_SYSTEM_NAME=iOS`,
`-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0` and
`-DCMAKE_OSX_SYSROOT=iphoneos` or `iphonesimulator`.

Generated outputs captured from the native CI run:
- macOS: [Package.swift](macos/Package.swift), [module.modulemap](macos/module.modulemap)
- iOS device and Simulator: [Package.swift](ios/Package.swift), [module.modulemap](ios/module.modulemap)

The test compares both generated files byte-for-byte against these snapshots.
The native integration test builds and links independent C++ and Swift
C++-interop consumers in Debug and Release, checks exact archive and
existing bundle bytes, and does not execute iOS binaries. Matching header
names, public imports and platform mismatches are rejected.

```sh
python3 tests/verify-mixed-static-archive-bundles.py
```
