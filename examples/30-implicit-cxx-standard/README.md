# Preserve the implicit C++ compiler standard

The CMake target requires at least C++11 through `target_compile_features`,
but does not set `CXX_STANDARD` or `CXX_EXTENSIONS`. A native GCC 14.2.0
compiler already satisfies that requirement using GNU C++17. Its evaluated
compile group has neither an explicit language standard nor a `-std=` flag.

The converter reads the compiler's CMake identification data and verifies
it against the same configure's CMake File API toolchain. The generated
[Package.swift](SDK/Package.swift) therefore
contains `cxxLanguageStandard: .gnucxx17`; the original CMake project is
not changed. Other compilers can report different defaults. The example
snapshot corresponds to the Ubuntu/GCC default mode.

```sh
work="$(mktemp -d)"
cp -R examples/30-implicit-cxx-standard/SDK "$work/input"
./build/cmake2spm "$work/input" --stage-exclude Package.swift --stage-dir "$work/staged"
cp -R examples/30-implicit-cxx-standard/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

The fixture's independent C++ consumer also uses GNU C++17. For another
compiler, use the standard identified in the generated manifest. The native
Ubuntu suite checks the snapshot and builds both consumers without CMake.

```sh
python3 tests/verify-examples.py --case implicit-cxx-standard --check-snapshots
```

## Build the checked-in package

```sh
swift build --package-path examples/30-implicit-cxx-standard/SDK
```
