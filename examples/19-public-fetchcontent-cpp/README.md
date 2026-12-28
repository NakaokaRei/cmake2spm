# C++17/C++20 PUBLIC source dependency graph with PRIVATE pugixml

Five selected static C++ libraries form a PUBLIC dependency diamond.
Alpha privately uses the real pinned pugixml v1.15 source. Beta and Delta
publicly link Alpha; Gamma publicly links Beta; Omega publicly links Gamma
and Delta. Alpha's public C++ value type is visible through Omega.

```text
          Omega
          /   \
       Gamma  Delta
         |     |
        Beta   |
          \   /
          Alpha ── PRIVATE ── pugixml
```

Build cmake2spm with CMake 4.5 or newer as described in the
[examples index](../README.md). From the repository root on Linux or macOS:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/19-public-fetchcontent-cpp/SDK --stage-dir "$work/staged" \
  -DCMAKE_BUILD_TYPE=SwiftPM -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_CXX_SCAN_FOR_MODULES=OFF --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/19-public-fetchcontent-cpp/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" AlphaConsumer
```

For C++20, start with a new work directory, change the CMake standard to
20 and change the consumer's `cxxLanguageStandard` to `.cxx20`.
These are explicit project options. Module scanning is disabled for the
ordinary-header source project, and the upstream position-independent code
flag is explicitly omitted for SwiftPM. No target names, dependency map,
or FetchContent acquisition flag is needed.

The generated [C++17](../generated/public-fetchcontent-cpp17/Package.swift)
and [C++20](../generated/public-fetchcontent-cpp20/Package.swift) manifests
have five public products and one PRIVATE pugixml target. The independent
Omega consumer verifies 85, and the Alpha consumer verifies 42. The Swift
consumer enables Swift's C++ interoperability. Pugixml headers are not
exported as a public module.

The local PUBLIC closure must use matching explicit ISO C++17 or C++20
compile modes, disjoint public headers and proven CMake include provenance.
Mixed local C/C++ closures, GNU dialects, exported compiler settings, and
local PRIVATE links are not inferred. See the [mixed-link example](../20-mixed-public-fetchcontent-cpp/README.md) for direct PRIVATE fetched links at multiple local graph depths.

```sh
python3 tests/verify-examples.py --case public-fetchcontent-cpp17 --check-snapshots
python3 tests/verify-examples.py --case public-fetchcontent-cpp20 --check-snapshots
```

The wrapper declares pugixml's Unix math link explicitly so an independent
Swift consumer does not rely on the C++ compiler driver's implicit libm.
