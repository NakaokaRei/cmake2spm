# Mixed SDK with source, binary and generated-header dependencies

`CMakeLists.txt` combines multiple local static libraries and external
dependencies:

```text
ExampleSDK
├── sdk-core
│   ├── sdk-json ── cjson (FetchContent source)
│   ├── RemoteNumber (prebuilt archive mapped to XCFramework)
│   └── generate-version (pre-generated header)
└── sdk-metrics
```

The C++17 variant also links a PRIVATE header-only INTERFACE target,
`sdk-private-headers`, into `sdk-core`. Its include path and compile
definition are preserved without creating another SwiftPM target.

Inspect the actual generated manifests:
[C SDK](../generated/mixed-sdk/Package.swift) and
[C++17 SDK](../generated/mixed-sdk-private-cpp/Package.swift).

## Convert and run

Use macOS with CMake 4.5+, a compatible `plutil`, Git HTTPS access, and
SwiftPM. Build cmake2spm from the repository root using the
[examples index](../README.md). The runner stages a copy, verifies and
extracts the synthetic XCFramework fixture, creates the binary mapping, and
runs the converter with the correct architecture and configuration.

```sh
out="$(mktemp -d)/example"
python3 tests/verify-examples.py --case mixed-sdk \
  --case mixed-sdk-private-cpp --check-snapshots --output "$out"
cat "$out/mixed-sdk/staged/Package.swift"
cat "$out/mixed-sdk-private-cpp/staged/Package.swift"
```

Both independent Swift consumers run in Debug and Release with CMake
blocked. The C variant checks `sdk_answer() == 44`, the C++17 variant
checks `sdk_answer() == 47`. To rerun either consumer from the staged files:

```sh
swift run --package-path "$out/mixed-sdk/Consumer" -c release Consumer
swift run --package-path "$out/mixed-sdk-private-cpp/Consumer" -c release Consumer
```

## Converter options

For the C variant, the runner invokes the equivalent of the following
command against its prepared `input` and `binary-map.json` files, with a
new output path:

```sh
work="$out/mixed-sdk"
arch="$(uname -m)"
./build/cmake2spm "$work/input" ExampleSDK --headers include \
  --stage-dir "$work/regenerated" --auto-fetchcontent \
  --package-map "$work/binary-map.json" \
  --prebuilt-header generate-version=version/version.h \
  "-DCMAKE_OSX_ARCHITECTURES=$arch" -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DENABLE_CUSTOM_COMPILER_FLAGS=OFF \
  --omit-flag=-fvisibility=hidden
```

The C++17 variant uses the same preparation with
`--private-interfaces -DEXAMPLE_SDK_PRIVATE_CPP=ON`. The original
CMake source does not need to be modified.

To inspect without building, run:

```sh
python3 tests/verify-examples.py --case mixed-sdk --manifest-only \
  --output "$(mktemp -d)/example"
```

Runtime validation requires macOS. On Linux with JSON-capable `plutil`,
manifest-only inspection is possible; CI does not claim Linux binary linkage.
