# Multi-level PUBLIC source dependencies with a shared PRIVATE fetched library

Five selected C static libraries form a diamond-shaped PUBLIC dependency
graph. Alpha privately compiles the pinned cJSON source; Beta and Delta
both PUBLIC-link Alpha. Gamma PUBLIC-links Beta, and Omega PUBLIC-links
Gamma and Delta. Omega's public API returns the AlphaValue type.

```text
          Omega
          /   \
       Gamma  Delta
         |     |
        Beta   |
          \   /
          Alpha ── PRIVATE ── cJSON
```

Build cmake2spm using CMake 4.5 or newer as described in the
[examples index](../README.md). From the repository root on macOS or Linux:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/18-public-fetchcontent-diamond/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/18-public-fetchcontent-diamond/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" AlphaConsumer
```

The [generated manifest](../generated/public-fetchcontent-diamond/Package.swift)
includes five public products, preserves each direct dependency, and emits
one internal cJSON target. This conversion verifies the evaluated public
include paths and their CMake provenance across the transitive graph.
The independent Omega-only consumers verify the value 85, and the
Alpha-only consumer verifies 42. No private cJSON API is exported.

This mode covers verified C static-library graphs with only PUBLIC local
links and PRIVATE fetched dependencies at the leaves. It rejects cycles,
unproven or ambiguous public headers, local PRIVATE links, and extra
exported compiler settings. See the [C++ example](../19-public-fetchcontent-cpp/README.md)
for explicit ISO C++17/C++20 graphs. The [mixed-link example](../20-mixed-public-fetchcontent-cpp/README.md) also exercises direct PRIVATE fetched links in nonleaf products. The conversion command does not need
target names or dependency acquisition options.

```sh
python3 tests/verify-examples.py --case public-fetchcontent-diamond --check-snapshots
```
