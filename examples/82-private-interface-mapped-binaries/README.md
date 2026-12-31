# Private INTERFACE wrapper with source and mapped binary libraries

`Implementation` forwards two named local imported static archives and one
ordinary static source target. The consuming library links the wrapper privately.
The generated package omits the INTERFACE target, exposing only the SDK product.
Each archive is validated against its XCFramework slice; the wrapper must not
add usage requirements. The binary files are prepared locally rather than
committed. This example uses the explicit macOS binary mapping mode.

On Apple Silicon with Xcode, CMake 4.5 or newer, and SwiftPM:

```sh
work="$(mktemp -d)"
cp -R examples/82-private-interface-mapped-binaries/SDK "$work/input"
python3 examples/82-private-interface-mapped-binaries/prepare.py "$work/input"
./build/cmake2spm "$work/input" SampleSDK --headers include \
  --forward-private-interfaces --package-map "$work/input/package-map.json" \
  --macos-minimum 13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 --stage-dir "$work/staged"
swift build --package-path "$work/staged"
```

See the actual generated [Package.swift](SDK/Package.swift) and private header
[module map](SDK/SwiftPMHeaders/Offset/module.modulemap). On Linux the preparation
script uses Clang and llvm-ar to create real Mach-O archives for manifest
verification, not native linking. CI compares the generated snapshot on Linux
and macOS, then builds and runs the Swift consumer in Debug and Release on macOS.
