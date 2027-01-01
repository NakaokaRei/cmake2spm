# Runtime resources with PUBLIC and PRIVATE static dependencies

This variant adds one local XML file and one CMake-configured text file to
[example 86](../../README.md). The source/binary dependency graph is unchanged.
SwiftPM packages both files in a separate `WrapperResources` product.
The source targets continue using the evaluated CMake compile settings;
the binary XCFrameworks are copied unchanged.

See the native generated [Package.swift](Package.swift), [header tree](SwiftPMHeaders),
and [resources and Swift accessor](SwiftPMResources). The preparation command
assembles the base SDK input and this variant; the generated files document the
exact output for both iOS destinations.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
python3 tests/verify-ios-pugixml.py --prepare-mixed-resource-graph "$work/input"
sdk=iphoneos
slice=ios-arm64
cmake2spm "$work/input" Wrapper --headers include \
  --auto-xcframework --export-dependency-headers --forward-private-interfaces \
  --resource-dir assets --configured-resource configured/settings.txt \
  --stage-dir "$work/generated" \
  -DPUGI_RESOURCES=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= \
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

The native test `python3 tests/verify-ios-pugixml.py --bin ./build/cmake2spm`
builds and links independent C++ and Swift resource-only executables for
device and Simulator in Debug and Release without invoking CMake. It
checks the resource bundle bytes, the exact header and manifest output,
both original XCFrameworks, and the pugixml license. It does not execute
on iOS.
