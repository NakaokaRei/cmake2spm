# Getting started

[Documentation index](README.md)

## When is it useful?

- **Use an existing C or C++ library from Swift.** Generate a SwiftPM package
  from an upstream project that ships CMake files but no `Package.swift`.
- **Add SwiftPM support without replacing CMake.** Use the generated manifest as
  a starting point for a SwiftPM build while keeping CMake for existing users.
- **Test whether a target can build from source with SwiftPM.** For supported
  targets, try a library or command-line tool locally without first creating
  an XCFramework or maintaining a separate hand-written manifest.

This is not a general CMake-to-SwiftPM migration tool. It does not automatically
map external packages such as those found by `find_package()`. Review the
generated manifest and test it on the platforms you intend to support. See
[the supported subset](conversion.md#supported-subset) for details.

## Why build from source instead of shipping a binary?

See [the README](../README.md#why-build-from-source-instead-of-shipping-a-binary)
for the trade-offs between source packages and prebuilt binaries.

## Quick start

Build the C++17 CLI with CMake 4.2+ on Linux or macOS. CMake downloads a
checksum-pinned nlohmann/json dependency when configuring the CLI. The converter
has no Python runtime dependency. Generate with CMake 4.2+ and a C toolchain;
build the generated package with Swift 5.9+. The CI matrix uses CMake 4.5.1
and the Swift toolchain installed on each runner.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/cmake2spm examples/01-c-adder/CAdder --list-targets
work=$(mktemp -d)
./build/cmake2spm examples/01-c-adder/CAdder CAdder --headers include \
  --stage-exclude Package.swift --stage-dir "$work/CAdder"
swift build --package-path "$work/CAdder"
cp -R examples/01-c-adder/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" Consumer
```

In this bundled example, the first argument is the CAdder project directory and the
second is the CMake target; they do not need to match. For example, the
[xxHash walkthrough](conversion.md#build-a-cmake-command-line-executable-with-swiftpm)
uses the `xxHash` directory and the `xxhsum` target.

Pass `--cmake-source path` if CMake's source root is a subdirectory. Use
`--header path/to/public.h` (repeatable) for an explicit Clang module map, or
`--headers dir` for a conventional public include directory. Paths are
relative to the package root. Supply CMake cache values as `-DNAME=VALUE`.
The tool refuses to overwrite an existing package manifest. The bundled
CAdder manifest is checked in beside CMakeLists.txt; use `--stage-exclude
Package.swift` to regenerate it into a separate directory, or just run
`swift build --package-path examples/01-c-adder/CAdder`.

## Build cmake2spm itself with SwiftPM

Run `swift build` or `swift run cmake2spm --help` from the repository root.
SwiftPM builds the C++ tool without invoking CMake or downloading dependencies.
Using the compiled tool to **convert** a project still requires CMake.

The root `Package.swift` is generated from the CMake CLI and its internal
`cmake2spm_core` library, not maintained by hand. To regenerate it with an already built executable:

```sh
out=$(mktemp)
./build/cmake2spm . cmake2spm --executable --print-manifest \
  --private-interfaces --auto-fetchcontent --stage-exclude build \
  --stage-exclude SwiftPMFetchContent --stage-exclude SwiftPMHeaders \
  --target-exclude examples --target-exclude tests --target-exclude docs \
  -DBUILD_TESTING=OFF --macos-minimum 10.15 > "$out" &&
  mv "$out" Package.swift
```

The target exclusions keep example fixtures, tests and documentation in
the checkout without letting SwiftPM scan them as source-target resources.
`--macos-minimum 10.15` records the macOS deployment minimum required by
`std::filesystem` in the SwiftPM manifest. The flag only changes the manifest;
it does not change the SDK or configure flags CMake uses.

CMake declares the pinned nlohmann/json dependency through FetchContent.
Regeneration resolves a fresh snapshot and translates its header-only include
requirement. The checked-in copy of the same single header lets SwiftPM
build without a download. See the [pinned header and license](../SwiftPMFetchContent/nlohmann_json/README.md).

Either a CMake-built or a SwiftPM-built `cmake2spm` can regenerate the manifest.
The self-host test builds with CMake blocked, then uses CMake to resolve the
pinned dependency and compares the regenerated manifest, internal module map,
header, and license
byte-for-byte. The regeneration step itself requires GitHub access for the
pinned archive; building with SwiftPM does not.
