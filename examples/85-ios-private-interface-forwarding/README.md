# Static iOS XCFramework with flat PRIVATE INTERFACE forwarding

A CMake INTERFACE library forwards the imported pugixml 1.15 XCFramework
and a project-owned static Offset library to Wrapper. Neither dependency is
exposed by the public Wrapper header. The generated Swift package retains
Offset as a source target and PugiBinary as a local binary target; it does not
create a target for the INTERFACE wrapper. Each native slice is validated.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
python3 tests/verify-ios-pugixml.py --prepare-flat-forwarding "$work/input"
sdk=iphoneos
slice=ios-arm64
cmake2spm "$work/input" Wrapper --headers include \
  --auto-xcframework --forward-private-interfaces \
  --stage-dir "$work/generated" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DPUGI_ARCHIVE="Vendor/PugiBinary.xcframework/$slice/libpugixml.a" \
  -DPUGI_HEADERS="Vendor/PugiBinary.xcframework/$slice/Headers"
```

For the Simulator, set `sdk=iphonesimulator` and
`slice=ios-arm64-simulator`; use the identifiers printed during preparation.
No package-map JSON is needed. This mode is limited to a single selected
static library, a flat or nested PRIVATE wrapper tree with distinct local static leaves
and named existing static XCFramework imports. Repeated or cyclic wrappers, raw/remote
archives, dynamic frameworks, transitive source leaves, public wrappers and generated headers or sources
remain outside this forwarding mode. For runtime data, see the
[resource variant of example 86](../86-ios-public-private-source-graph/variants/resources/README.md).

To use the nested wrapper tree variant, repeat the conversion into a fresh
staging directory with `-DPUGI_NESTED_FORWARDING=ON`. The generated manifest
and header tree must be byte-identical to the flat variant.

Run the native test with `python3 tests/verify-ios-pugixml.py --bin ./build/cmake2spm`.
The independent C++ client is built and linked for device and Simulator in
Debug and Release with CMake disabled. The test does not execute on iOS.
The [generated Package.swift](SDK/Package.swift) and
[header snapshot](SDK/SwiftPMHeaders/Offset/module.modulemap) are captured
from identical native device and Simulator conversions. The native test
requires their exact file sets and bytes, and preserves the upstream pugixml
license in the staged package.
