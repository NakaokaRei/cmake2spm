# Configure-generated header from a build-only include directory

`ConfiguredSDK` includes `configured.h` through a CMake build-directory
include path. CMake writes that private header with `configure_file` during
configuration. A separately named order-only utility is present, but must not
execute during conversion. The explicit options identify the configure output
and its direct utility dependency. The converter mirrors that exact build
input into `private/configured.h` and rewrites only the proven include path.

Requires CMake 4.5+ and Swift 6.2+ on Linux or macOS. From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/33-configured-header-build-include/SDK ConfiguredSDK \
  --headers include --generated-header=private/configured.h \
  --prebuilt-header=generate-definitions=private/configured.h --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/33-configured-header-build-include/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers expect 42. The original source tree is unmodified and the
utility's `utility-ran` marker is never created. An unrelated generated-header
alias cannot replace the actual build-relative include evidence.
See the [generated manifest](../generated/configured-header-build-include/Package.swift).

```sh
python3 tests/verify-examples.py --case configured-header-build-include --check-snapshots
```
