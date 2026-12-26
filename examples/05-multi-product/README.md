# Multiple products with shared and private dependencies

`SDK` contains four ordinary static CMake library targets:

```text
RootA ── PUBLIC ──┐
                  ├── Shared ── PRIVATE ── Hidden
RootB ── PUBLIC ──┘
```

`RootA` and `RootB` expose `SharedInput` from the `Shared` public
header. `Shared` uses `Hidden` internally; neither root can include
the private dependency header.

From the repository root, after building cmake2spm, explicitly select
three public products:

```sh
mkdir -p /tmp/multi-product-selected
./build/cmake2spm examples/05-multi-product/SDK RootA RootB Shared \
  --export-dependency-headers --narrow-target-path \
  --stage-dir /tmp/multi-product-selected/staged
cat /tmp/multi-product-selected/staged/Package.swift
cp -R examples/05-multi-product/PublicConsumer /tmp/multi-product-selected/
swift run --package-path /tmp/multi-product-selected/PublicConsumer SwiftConsumer
swift run --package-path /tmp/multi-product-selected/PublicConsumer CConsumer
```

Alternatively omit target names to discover all four eligible libraries
automatically, including the independently selectable `Hidden` product:

```sh
mkdir -p /tmp/multi-product-auto
./build/cmake2spm examples/05-multi-product/SDK \
  --export-dependency-headers --narrow-target-path \
  --stage-dir /tmp/multi-product-auto/staged
cat /tmp/multi-product-auto/staged/Package.swift
cp -R examples/05-multi-product/{PublicConsumer,HiddenConsumer,CombinedConsumer} /tmp/multi-product-auto/
swift run --package-path /tmp/multi-product-auto/PublicConsumer SwiftConsumer
swift run --package-path /tmp/multi-product-auto/HiddenConsumer SwiftConsumer
swift run --package-path /tmp/multi-product-auto/CombinedConsumer SwiftConsumer
```

The converter gives the PRIVATE implementation a distinct internal target
and exposes a separate public facade for the explicitly imported `Hidden`
product. Both configurations keep the implementation headers and private API
out of the ordinary public consumer. In the explicit-selection configuration,
SwiftPM may still recognize the empty transitive Clang module named `Hidden`;
recognizing a module is not the same as exposing its functions. In the
automatic configuration the public consumer must not be able to import the
unselected `Hidden` facade. Selecting that product explicitly exposes its API.
The implementation is compiled once.

Run the two configurations and independent native/Swift consumers in Debug
and Release (with CMake blocked during consumer builds). The runner also checks
that attempting to call `hidden_offset()` from the public consumer fails to compile:

```sh
python3 tests/verify-examples.py --case multi-product-selected --case multi-product-automatic \
  --output /tmp/cmake2spm-multi-product
```

Use new output directories each time. The generated snapshot files are
linked from the [examples index](../README.md).
