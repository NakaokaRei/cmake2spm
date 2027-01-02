# Static iOS XCFramework with PUBLIC and PRIVATE dependencies

Wrapper's public C++ header includes Lower, whose public header exposes the
pugixml 1.15 API. Wrapper also privately links an INTERFACE tree forwarding
a second static XCFramework (Side) and a local static Offset target.
The generated Swift package preserves the PUBLIC header closure, both
binary targets and the distinct source targets, but omits the INTERFACE
wrappers.

See the generated [Package.swift](SDK/Package.swift) and
[public headers and module maps](SDK/SwiftPMHeaders), captured from native
iOS device and Simulator builds with identical output.

On Apple Silicon with Xcode, CMake 4.5+, Ninja and Swift 6.2+:

```sh
work="$(mktemp -d)"
python3 tests/verify-ios-pugixml.py --prepare-mixed-graph "$work/input"
sdk=iphoneos
slice=ios-arm64
cmake2spm "$work/input" Wrapper --headers include \
  --auto-xcframework --export-dependency-headers --forward-private-interfaces \
  --stage-dir "$work/generated" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DPUGI_ARCHIVE="Vendor/PugiBinary.xcframework/$slice/libpugixml.a" \
  -DPUGI_HEADERS="Vendor/PugiBinary.xcframework/$slice/Headers" \
  -DSIDE_ARCHIVE="Vendor/Side.xcframework/$slice/libSide.a" \
  -DSIDE_HEADERS="Vendor/Side.xcframework/$slice/Headers"
```

For the Simulator, use `sdk=iphonesimulator` and
`slice=ios-arm64-simulator`; preparation prints the exact paths for
each platform. No package-map JSON is needed. Public INTERFACE forwarding,
repeated or cyclic wrappers, duplicate imports across the direct and
forwarded paths, transitive source leaves, raw/remote/dynamic
binary mappings and generated sources are not supported by this
composition. See the [configured-header variant](variants/configured-header/README.md)
for a proven private configure output in a forwarded source leaf, or the
[resource variant](variants/resources/README.md) for shipping local and
configured runtime data separately.

Native verification: `python3 tests/verify-ios-pugixml.py --bin ./build/cmake2spm`.
The independent C++ consumer builds and links in Debug and Release on both
iOS destinations without CMake. It calls the publicly exposed pugixml API
and Wrapper's function. The verification checks matching generated
manifests and header trees, the original upstream license and both complete
XCFrameworks. It does not run the executables on iOS.
