# Native macOS archive inference with the minimum invocation

The project contains two independent static C++ products. `PugiArchive`
privately links a pinned pugixml 1.15 archive through a CMake STATIC IMPORTED
target with an exact public HEADERS file set. `Standalone` has no external
dependency. The CMake project declares its macOS architecture and minimum
deployment target; no conversion-specific CMake option is needed.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
cp -R examples/88-default-native-apple-archives/SDK "$work/input"
python3 examples/87-cxx-inferred-archive/prepare.py "$work/input"
cmake2spm "$work/input" --stage-dir "$work/staged"
cp -R examples/88-default-native-apple-archives/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" CppSmoke
swift run --package-path "$work/Consumer" SwiftSmoke
```

The staging directory must not already exist. The converter checks the
evaluated CMake project and proven arm64 macOS archive platform before
selecting XCFramework packaging. The two source products are exported;
the binary is an implementation dependency. No package map, target names
or `--auto-xcframework` switch is needed.

The first automatic mode is limited to native macOS, direct PRIVATE named
STATIC imports with known local archive inputs, independent local static
products, and an explicit deployment target in CMake. It does not infer
UNKNOWN imports, arbitrary external files, PUBLIC or INTERFACE forwarding,
iOS destinations or different user-selected conversion modes. Unsupported
graphs stay on the ordinary conversion path.

```sh
python3 tests/verify-default-apple-archives.py
```

The native CI-generated [Package.swift](variants/macos/Package.swift) and
[module.modulemap](variants/macos/module.modulemap) are committed beside this
example. The test compares both files byte-for-byte.

The integration test compares the bare invocation with the explicit
XCFramework invocation, verifies the generated archive bytes and module map,
runs independent C++ and Swift C++-interop clients in Debug and Release,
and rejects PUBLIC and wrong-platform archives without partial output.
Native evidence is macOS execution, not iOS linkage.
