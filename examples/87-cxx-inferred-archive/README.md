# Infer a C++ module map and package pugixml archives

This example prepares pinned pugixml 1.15 static archives for macOS, iOS
device and Simulator. There is no module map or XCFramework in the input.
CMake declares the archive with a named, private imported target and its
exact public C++ HEADERS file set. cmake2spm packages the selected archive
unchanged and creates a module map with `requires cplusplus` and the two
declared headers. No package-map JSON is needed. The source library
`PugiArchive` calls pugixml privately.

Requirements: Apple Silicon, Xcode, CMake 4.5+, Ninja and Swift 6.2+.

```sh
work="$(mktemp -d)"
cp -R examples/87-cxx-inferred-archive/SDK "$work/input"
python3 examples/87-cxx-inferred-archive/prepare.py "$work/input"
export CMAKE_GENERATOR=Ninja
cmake2spm "$work/input" PugiArchive --headers include --auto-xcframework \
  --stage-dir "$work/staged" -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE=
cp -R examples/87-cxx-inferred-archive/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug CppSmoke
swift run --package-path "$work/Consumer" -c release CppSmoke
swift run --package-path "$work/Consumer" -c debug SwiftSmoke
swift run --package-path "$work/Consumer" -c release SwiftSmoke
```

Use a new staging directory for the combined iOS XCFramework:

```sh
cmake2spm "$work/input" PugiArchive --headers include --auto-xcframework \
  --ios-device-and-simulator --stage-dir "$work/staged-ios" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE=
```

The generated files captured from native CI are available for both platforms:

- macOS: [Package.swift](variants/macos/Package.swift), [module.modulemap](variants/macos/module.modulemap)
- iOS device and Simulator: [Package.swift](variants/ios/Package.swift), [module.modulemap](variants/ios/module.modulemap)

The integration test compares each generated file byte-for-byte against these snapshots.

The source project must configure to the correct archive for each SDK.
The module name must match the imported target's unqualified name and
archive filename. C++ module inference requires exclusively C++ compile
groups and at least one C++ header extension in the explicit file set
or canonical include directory. The [find_library variant](variants/find-library/README.md)
uses no file set, only an ordinary include directory. Ambiguous `.h`-only
C++ inputs and mixed C/C++ compilation are not inferred. No source tree is modified. The original pugixml
license is retained. The [mixed existing XCFramework variant](variants/mixed-existing/README.md) combines the raw pugixml archive with a pinned xxHash XCFramework for a single configured Apple destination.

```sh
python3 tests/verify-cxx-inferred-archive.py
```

The integration test exercises macOS execution and native iOS
device/Simulator Debug and Release links of independent C++ and Swift C++-interop consumers with CMake unavailable, checks
the original archive bytes and exact headers/module maps, and rejects an
unproven mixed-language fixture. iOS execution is not claimed.
