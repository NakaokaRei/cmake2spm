# Private configured headers in a PUBLIC source dependency graph

Root, Middle, and Leaf are local static libraries. Root links Middle PUBLIC,
Middle links Leaf PUBLIC, and Root's public header uses the transitive
LeafValue type. Each target also runs
configure_file for a distinct implementation-only config.h, listed in its
own CMake sources and reached through a PRIVATE include directory. The
converter verifies and mirrors those headers without exporting them.

The C example is in SDK; SDKCpp compiles the same shape as ISO C++20
with C++ module scanning disabled.
Requires CMake 4.5+, Swift 6.2+, and the corresponding native compiler.
From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/38-public-configured-graph/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/38-public-configured-graph/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

For the C++20 variant:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/38-public-configured-graph/SDKCpp --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/38-public-configured-graph/ConsumerCpp "$work/"
swift run --package-path "$work/ConsumerCpp" SwiftConsumer
swift run --package-path "$work/ConsumerCpp" CppConsumer
```

Both consumers link through Root and verify that the public LeafValue type
remains usable. The result is 42. Source directories are disjoint; each
target has its own generated private header and local header search path,
and none of the private macros is part of the public modules. See the actual
[C manifest and staged metadata](../generated/public-configured-graph/)
and [C++20 manifest and staged metadata](../generated/public-configured-graph-cpp20/).
Selecting all three explicitly produces the same package. Selecting Root and
Middle alone still retains Leaf as a transitive target, without publishing a
separate Leaf product. Selecting just Root also retains both transitive
targets without publishing corresponding products:

```sh
./build/cmake2spm examples/38-public-configured-graph/SDK Root --stage-dir "$work/single"
cat "$work/single/Package.swift"
```

The subset and single-product manifests and their internal module maps are
included in each generated snapshot.

```sh
python3 tests/verify-examples.py --case public-configured-graph \
  --case public-configured-graph-cpp20 --check-snapshots
```
