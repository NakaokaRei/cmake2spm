# Examples

Build the converter once from the repository root:

```sh
cmake -S . -B build
cmake --build build
```

| Example | What it demonstrates | CI runtime |
| --- | --- | --- |
| [01-c-adder](01-c-adder/) | One C library with a public header and a Swift consumer | Linux / macOS |
| [02-modular-cpp](02-modular-cpp/) | One C++ library linking an internal C++ target, exposed to Swift through a C API | Linux / macOS |
| [03-mixed-sdk](03-mixed-sdk/) | Internal libraries, a commit-pinned cJSON source checkout, a commit-pinned prebuilt archive mapped to an XCFramework, and a pre-generated header; also available with a C++17 core and a private header-only dependency | macOS |
| [04-runtime-data](04-runtime-data/) | A C library reading a file packaged in a Swift resource bundle | Linux / macOS |

To inspect the exact manifests from a successful [SwiftPM compatibility run](https://github.com/NakaokaRei/cmake2spm/actions/workflows/swiftpm.yml),
sign in to GitHub and open its **Artifacts** section. Download
`example-manifests-ubuntu-24.04` (three examples) or `example-manifests-macos-26`
(all examples, including both mixed SDK variants). The archives contain the generated `Package.swift` files, the
runtime-data example’s generated `Resources.swift`, and the commit and
toolchain versions. They do not contain the full buildable examples. Downloads expire after 30 days; the command below regenerates them locally.

Run the same examples as CI and keep the generated manifests:

```sh
python3 tests/verify-examples.py --output /tmp/cmake2spm-demo
```

Use `--case c-adder`, `--case modular-cpp`, `--case mixed-sdk`,
`--case mixed-sdk-private-cpp`, or `--case runtime-data` to select an example. Output directories must be new; omit `--output` to use a temporary
directory. The runner generates the manifest in a copy, then builds and executes
a Swift consumer in Debug and Release with CMake blocked from the build.

To inspect the mixed example without building:

```sh
python3 tests/verify-examples.py --case mixed-sdk --manifest-only --output /tmp/cmake2spm-mixed
cat /tmp/cmake2spm-mixed/mixed-sdk/staged/Package.swift
```

The mixed example requires CMake 4.5+, Git HTTPS access for its two pinned
dependencies, and a compatible `plutil`. Its XCFramework comes from a checked-in
synthetic fixture, not from a third-party SDK. Conversion leaves the original
examples untouched. Ubuntu CI skips mixed runtime; a Linux machine with
JSON-capable `plutil` can inspect its manifest with the command above.

Use `--case mixed-sdk-private-cpp` for the same fixture with a C++17 core
and a private header-only CMake target. It retains the pinned cJSON source,
mapped XCFramework, and prebuilt header from the ordinary C example. The
private header directory and macro are compiler settings on `sdk_core`, not
another SwiftPM target. macOS CI runs both versions.
