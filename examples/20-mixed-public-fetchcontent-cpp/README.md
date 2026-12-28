# PUBLIC local dependencies and PRIVATE fetched links in the same C++ target

Five C++20 source libraries form a PUBLIC dependency diamond. Alpha,
Beta, and Omega each privately link the real pinned pugixml v1.15
source. Omega's public dependencies and its private fetched dependency
are interleaved in CMake's direct link order.

```text
Omega  ── PUBLIC  ── Gamma, Delta
Omega  ── PRIVATE ── pugixml
Gamma  ── PUBLIC  ── Beta
Beta   ── PUBLIC  ── Alpha
Beta   ── PRIVATE ── pugixml
Delta  ── PUBLIC  ── Alpha
Alpha  ── PRIVATE ── pugixml
```

All references to Alpha and pugixml denote shared targets, not duplicate
compilations. Build cmake2spm with CMake 4.5 or newer as described in
the [examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/20-mixed-public-fetchcontent-cpp/SDK \
  --stage-dir "$work/staged" -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_CXX_STANDARD=20 -DCMAKE_CXX_SCAN_FOR_MODULES=OFF --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/20-mixed-public-fetchcontent-cpp/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" AlphaConsumer
```

The [generated manifest](../generated/mixed-public-fetchcontent-cpp20/Package.swift)
preserves the direct dependencies and evaluated include order. Every local
library is a separate product. The private pugixml include path is verified
against its direct CMake link; its headers are not publicly exported.
The independent Omega-only consumers verify the public value 85, and the
Alpha-only consumer verifies 42.

The explicit CMake configuration selects ordinary C++20 headers, not C++
language modules, and omits an upstream position-independent-code flag for
SwiftPM. No dependency acquisition options, mapping file, or target names
are needed. This subset requires ordinary, direct fetched include roots
with verified provenance and rejects ambiguous or system/generated include
paths, mixed language modes, and public fetched links.

```sh
python3 tests/verify-examples.py --case mixed-public-fetchcontent-cpp20 --check-snapshots
```

The wrapper declares pugixml's Unix math link explicitly so an independent
Swift consumer does not rely on the C++ compiler driver's implicit libm.
