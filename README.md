# cmake2spm

Generate a source-based `Package.swift` for one CMake static C library.
CMake runs during generation only. SwiftPM compiles the original C sources;
no prebuilt library, binary target, or CMake build plugin is used.

## Quick start

Build the C++17 CLI with CMake 4.2+ on Linux or macOS. CMake downloads a
checksum-pinned nlohmann/json dependency when configuring the CLI. The converter
has no Python runtime dependency. Generate with CMake 4.2+ and a C toolchain;
build the generated package with Swift 5.9+.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/cmake2spm CAdder CAdder --headers include
swift build --package-path CAdder
swift run --package-path Consumer Consumer
```

Pass `--cmake-source path` if CMake's source root is a subdirectory. Use
`--header path/to/public.h` (repeatable) for an explicit Clang module map, or
`--headers dir` for a conventional public include directory. Paths are
relative to the package root. Supply CMake cache values as `-DNAME=VALUE`.
The tool refuses to overwrite an existing package manifest.

## Compatibility tests

`sh verify.sh` exercises the bundled example. `python3 verify-oss.py`
requires Python 3.12+ and tests pinned, SHA-256-checked upstream archives.
It creates a local Swift consumer, removes the entry-point CMakeLists.txt,
and builds and runs the consumer with SwiftPM in Debug and Release. The
fixtures are downloaded to temporary directories, not vendored.

| Library | Version | Runtime check |
| --- | --- | --- |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | Parse a JSON array |
| [xxHash](https://github.com/Cyan4973/xxHash) | 0.8.3 | Verify the XXH32 empty-input hash |
| [LZ4](https://github.com/lz4/lz4) | 1.10.0 | Compress and decompress a byte array |
| [Brotli](https://github.com/google/brotli) | 1.1.0 | Decode a byte array using the generated decoder and its common library |

Verified locally on x86_64 Linux with CMake 4.5.1 and Swift 6.2.4.
GitHub Actions runs the compatibility suite on Ubuntu 24.04 and macOS 15.

## Supported subset

The converter uses one evaluated CMake configuration and supports a single
static library product with its in-tree static link dependencies. Each target
must have one C compile group, checked-in sources, in-tree includes and simple
definitions. The system math library link (`m`) is supported. Generated or
build-only dependencies, external targets and overlapping source files are not
supported. Dependent targets are internal to the package: only the selected
product is exported, and public headers must not require separate dependency
module imports. It is not
a translation of arbitrary CMake semantics. Unmapped flags and dependencies
fail closed where reported by the File API. Fixture-level exceptions explicitly
acknowledge omitted flags: cJSON's `-fvisibility=hidden` and LZ4's and Brotli's `-fPIC`.
xxHash and Brotli configure a custom `SwiftPM` configuration to avoid importing CMake's
Release-only optimization flags. Passing tests does not prove ABI or build-flag
parity with the original CMake build. Run it only on CMake projects you trust,
because configure executes project code.

Next: a C++ source fixture (pugixml), then generated headers (zlib).
