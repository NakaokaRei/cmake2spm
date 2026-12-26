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

On macOS or Linux with CMake 4.5+, build cmake2spm from the repository
root as described in the [examples index](../README.md). Explicitly select
three public products:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/05-multi-product/SDK RootA RootB Shared \
  --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/05-multi-product/PublicConsumer "$work/"
swift run --package-path "$work/PublicConsumer" SwiftConsumer
swift run --package-path "$work/PublicConsumer" CConsumer
```

Alternatively omit target names to discover all four eligible libraries
automatically, including the independently selectable `Hidden` product:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/05-multi-product/SDK \
  --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
for consumer in PublicConsumer HiddenConsumer CombinedConsumer; do
  cp -R "examples/05-multi-product/$consumer" "$work/"
done
swift run --package-path "$work/PublicConsumer" SwiftConsumer
swift run --package-path "$work/HiddenConsumer" SwiftConsumer
swift run --package-path "$work/CombinedConsumer" SwiftConsumer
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
  --check-snapshots --output "$(mktemp -d)/example"
```

The converter infers public header staging from the evaluated PUBLIC links.
Adding `--export-dependency-headers` explicitly produces the same staged files.

Use new output directories each time. The generated snapshot files are
linked from the [examples index](../README.md).

For these staged projects, the converter infers the target layout and public
header staging from the evaluated PUBLIC and PRIVATE links. Adding
`--narrow-target-path --export-dependency-headers` explicitly produces the same
staged files. CI checks both this default and the explicit layouts.
