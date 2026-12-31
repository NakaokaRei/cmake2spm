# Private INTERFACE wrapper with source and mapped binary libraries

`Implementation` forwards two named local imported static archives and one
ordinary static source target. The consuming library links the wrapper privately.
The generated package omits the INTERFACE target, exposing only the SDK product.
Each archive is validated against its XCFramework slice; the wrapper must not
add usage requirements. The binary files are prepared locally rather than
committed. This example supports automatic reuse of existing local macOS XCFrameworks or explicit mapping.

On Apple Silicon with Xcode, CMake 4.5 or newer, and SwiftPM:

```sh
work="$(mktemp -d)"
cp -R examples/82-private-interface-mapped-binaries/SDK "$work/input"
rm "$work/input/Package.swift"
rm -r "$work/input/SwiftPMHeaders"
python3 examples/82-private-interface-mapped-binaries/prepare.py "$work/input"
mv "$work/input/package-map.json" "$work/package-map.json"
./build/cmake2spm "$work/input" SampleSDK --headers include \
  --forward-private-interfaces --auto-xcframework \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 --stage-dir "$work/staged"
swift build --package-path "$work/staged"
```

The converter follows the CMake wrapper to the named imports and uses the
XCFramework directories containing their actual arm64 macOS slices. It checks
each Mach-O member and the deployment minimum, so a bare archive or incorrect
platform is rejected. No JSON mapping is required. Alternatively, use the saved
`package-map.json` and replace `--auto-xcframework` with
`--package-map "$work/package-map.json"` to get the same manifest.

For a nested wrapper tree, reuse the same local XCFrameworks automatically and
configure the same example with
`-DSAMPLE_NESTED_WRAPPERS=ON`:

```sh
./build/cmake2spm "$work/input" SampleSDK --headers include \
  --forward-private-interfaces --auto-xcframework \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSAMPLE_NESTED_WRAPPERS=ON --stage-dir "$work/nested"
swift build --package-path "$work/nested"
```

The nested variant forwards the first binary and local static source through
`Inner` and the second binary through `Implementation`. Both configurations
produce the same committed manifest. Nested wrappers cannot add usage
requirements or repeat leaves. The saved explicit mapping may also be used
instead of `--auto-xcframework`, with the same output.

See the actual generated [Package.swift](SDK/Package.swift) and private header
[module map](SDK/SwiftPMHeaders/Offset/module.modulemap). On Linux the preparation
script uses Clang and llvm-ar to create real Mach-O archives for manifest
verification, not native linking. CI compares the generated snapshot on Linux
and macOS, then builds and runs the Swift consumer in Debug and Release on macOS.

To run both conversion modes and the negative tests:

```sh
python3 tests/verify-binary-map.py --mixed-only
```
