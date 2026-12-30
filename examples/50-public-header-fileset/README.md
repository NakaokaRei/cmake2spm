# PUBLIC HEADERS file set

A C++17 static library in a CMake subdirectory declares its public
headers with `target_sources(PUBLIC FILE_SET ... TYPE HEADERS)`.
The file set uses a source include root and the corresponding generated
build include root. A configure-generated `FileSet/Config.h` is public;
`Private.hpp` is used only by the implementation and is not exported.
The generated Swift package keeps the include namespace `FileSet/` and
copies exactly the declared public headers.

Requires CMake 4.5+ (codemodel v2.12), Swift 6.2+ and a C++ compiler.
From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/50-public-header-fileset/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/50-public-header-fileset/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

Both consumers verify the value 42. No CMake build or install is necessary.
See the [generated manifest](../generated/public-header-fileset/Package.swift)
and [generated public header](../generated/public-header-fileset/SwiftPMHeaders/FileSetSDK/FileSet/Config.h).

```sh
python3 tests/verify-examples.py --case public-header-fileset --check-snapshots
```
