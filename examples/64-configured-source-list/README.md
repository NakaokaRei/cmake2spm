# Configure-written CMake source list

This extends the [split installation example](../63-split-installed-package-metadata/README.md)
with a configure-written CMake script that defines literal C source and
private header lists. The converter verifies the actual script bytes,
direct inclusion, and equality of the source list with the evaluated
CMake target. It does not copy or execute that script during SwiftPM
builds. Arbitrary generated CMake scripts are not supported.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/64-configured-source-list/SDK --stage-dir "$work/staged"
cp -R examples/64-configured-source-list/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers verify the result 42 and public constant 40.
See the generated [Package.swift](../generated/configured-source-list/Package.swift).

```sh
python3 tests/verify-examples.py --case configured-source-list --check-snapshots
```
