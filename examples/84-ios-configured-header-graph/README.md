# Existing iOS XCFramework with private configured headers

This example models a local C++ SDK (Wrapper → Lower → Pugi::Binary), using
pugixml 1.15 as a static XCFramework with arm64 device and Simulator slices.
Lower configures a private `model_version.h` in the CMake build directory,
but exposes a separate public C++ header. SwiftPM builds the two local
libraries from source and references the existing XCFramework. Runtime data
is published as a separate WrapperResources product. Neither the private
header nor the resource product needs a CMake invocation when consuming
the staged Swift package.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
python3 tests/verify-ios-pugixml.py --prepare-configured-graph "$work/input"
sdk=iphoneos
slice=ios-arm64
cmake2spm "$work/input" Wrapper --headers include \
  --auto-xcframework --export-dependency-headers \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/generated" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DPUGI_ARCHIVE="Vendor/PugiBinary.xcframework/$slice/libpugixml.a" \
  -DPUGI_HEADERS="Vendor/PugiBinary.xcframework/$slice/Headers"
```

The preparation command verifies the pinned upstream archive hash and
creates both slices. For Simulator, set `sdk=iphonesimulator` and
`slice=ios-arm64-simulator`, use a fresh staging directory, and use the
exact slice identifiers printed by the preparation command.

See the [generated Package.swift](SDK/Package.swift) and committed generated
headers and resource files, captured from identical native iOS device and
Simulator conversions. The native test checks their file sets and bytes.

The converter infers the existing private configured header. Adding
`--generated-header generated/model_version.h` must produce the same
manifest, not bypass the ownership proof. Public generated headers,
borrowed build include directories and unrelated build files remain unsupported.

## Declare a utility dependency for a configured header

Repeat the conversion command above with a fresh staging directory and add:

```sh
-DPUGI_CONFIGURED_UTILITY=ON \
--prebuilt-header model-definitions=generated/model_version.h
```

This variant replaces `target_sources` for the configured header with a
utility dependency from `Lower`. The utility mapping supplies the exact
build-relative header; no redundant `--generated-header` is needed. The
converter proves the root configure output and its unique private consumer
without executing the utility. Both the device and Simulator must generate
the same committed files as the ordinary variant. The fixture deliberately
uses a failing command to catch accidental utility execution.

To verify the independent C++ and resource-only Swift consumers for the
device and Simulator (Debug and Release, with CMake disabled):

```sh
python3 tests/verify-ios-pugixml.py --bin ./build/cmake2spm
```

The native test builds and links iOS executables and verifies the resource
bundle contents; it does not run them on an iOS device or Simulator.
