# Public source libraries

This CMake SDK has three static source libraries. Both dependency edges are
PUBLIC: the public SDK header includes the transform header, which includes
a value type from the lowest-level library.

```text
SDK ── PUBLIC ── Transform ── PUBLIC ── Value
```

On macOS or Linux, build cmake2spm using CMake 4.5 or newer as described in
the [examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/07-public-source-sdk/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/07-public-source-sdk/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The converter selects all three products automatically, narrows each target's
path and stages its transitive public headers. Only the SDK product is needed
by the consumer. Both programs check that the resulting value is 42.

The [generated Package.swift](../generated/public-source-sdk/Package.swift)
shows the three products and target dependencies. CI compares the automatic
and explicit layouts and tests both consumers in Debug and Release without
CMake:

```sh
python3 tests/verify-examples.py --case public-source-sdk --check-snapshots
```
