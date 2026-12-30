# Multiple public and private HEADERS file sets

This C++17 static library declares independent PUBLIC source header sets
under `include/` and `compatibility/`, a configure-generated PUBLIC set
under the build directory, and a source-only PRIVATE implementation set.
CMake adds their base directories to the appropriate compile/interface
include paths. The converter stages the three named public headers under
one namespaced SwiftPM public header directory, without exposing the
private or unlisted headers. The original CMake include search paths are
retained for compiling the library.

Requires CMake 4.5+, Swift 6.2+, and a C++ compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/52-multiple-header-filesets/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/52-multiple-header-filesets/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

Both consumers check the value 42. No CMake build or install is required.
Inspect the [generated Package.swift](../generated/multiple-header-filesets/Package.swift)
and [generated header](../generated/multiple-header-filesets/SwiftPMHeaders/MultiFileSetSDK/SDK/Config.h).

```sh
python3 tests/verify-examples.py --case multiple-header-filesets --check-snapshots
```
