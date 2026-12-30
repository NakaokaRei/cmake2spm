# Public configured-header diamond

Root publicly links Middle and Side. Both publicly link the same Leaf.
Each static library has a configure-generated implementation header named
`config.h` in its own private include directory. The public root header
exposes the shared LeafValue type through both dependency paths.

```sh
./build/cmake2spm examples/38a-public-configured-diamond/SDK \
  --stage-dir /tmp/diamond-package
```

The converter retains one Leaf target, preserves both direct dependency
edges and isolates the four independent generated headers. Selecting
`Root` alone still retains the entire dependency graph, but publishes
only the Root product.

Review the [all-products Package.swift](../generated/public-configured-diamond/Package.swift)
and [Root-only Package.swift](../generated/public-configured-diamond/single/Package.swift).
A native CMake consumer and the SwiftPM C and Swift consumers exercise both paths of a shared static Leaf
counter (the result must be 12), providing a runtime check that the same
leaf implementation is used, as well as checking the result of 42.
The generated compiler macros do not become part of the public modules.

```sh
python3 tests/verify-examples.py --case public-configured-diamond --check-snapshots
```
