# Configure-generated private header in a forwarded static library

This variant extends the [runtime resource variant](../resources/README.md)
with a configure-generated header used privately by the forwarded Offset
source target. No explicit header mapping is required. The header is not
exported through the public module map.
SwiftPM packages both files in a separate `WrapperResources` product.
The source targets continue using the evaluated CMake compile settings;
the binary XCFrameworks are copied unchanged.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
python3 tests/verify-ios-pugixml.py --prepare-mixed-configured-graph "$work/input"
sdk=iphoneos
slice=ios-arm64
cmake2spm "$work/input" Wrapper --headers include \
  --auto-xcframework --export-dependency-headers --forward-private-interfaces \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/generated" \
  -DPUGI_RESOURCES=ON -DPUGI_CONFIGURED_OFFSET=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DPUGI_ARCHIVE="Vendor/PugiBinary.xcframework/$slice/libpugixml.a" \
  -DPUGI_HEADERS="Vendor/PugiBinary.xcframework/$slice/Headers" \
  -DSIDE_ARCHIVE="Vendor/Side.xcframework/$slice/libSide.a" \
  -DSIDE_HEADERS="Vendor/Side.xcframework/$slice/Headers"
```

For the Simulator use the slice paths printed by preparation.
Resources may not overlap either binary XCFramework or a compiled source.
A configured resource must be produced by CMake configure, not a build-time
custom command.

The configured header must belong to its sole private source owner. An explicit
`--generated-header generated/offset_value.h` is accepted only when it matches
the inferred file; public or unproven generated headers are rejected.

The [generated Package.swift](Package.swift), module maps, private header and resource files beside this README are the exact native converter output for both iOS destinations.

## Explicitly mapped configure utility

Turn on `-DPUGI_OFFSET_UTILITY=ON` and additionally pass
`--prebuilt-header offset-definitions=generated/offset_value.h` with the same
command above. The CMake utility has an order-only dependency from Offset;
the header already exists after configure. The utility is not run and the
resulting `Package.swift`, private header and resource files are identical
to the ordinary configured-header variant. A missing or incorrect mapping,
shared output, or additional compiled dependency is rejected.

The native test `python3 tests/verify-ios-pugixml.py --bin ./build/cmake2spm`
builds and links independent C++ and Swift resource-only executables for
device and Simulator in Debug and Release without invoking CMake. It
checks the resource bundle bytes, the exact header and manifest output,
both original XCFrameworks, and the pugixml license. It does not execute
on iOS.
