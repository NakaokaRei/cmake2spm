# libdeflate: selected diagnostic flags

[libdeflate 1.25](https://github.com/ebiggers/libdeflate/tree/v1.25) builds a
static C library from portable and architecture-specific compression sources.
This Linux example selects the static library with the shared library, tools
and upstream tests disabled. The converter automatically selects its target
and public header. `--omit-standard-flags` explicitly leaves the supported
diagnostic flags to SwiftPM; it does not omit arbitrary compiler options.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.25 https://github.com/ebiggers/libdeflate.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = c8c56a20f8f621e6a966b716b31f1dedab6a41e3
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DLIBDEFLATE_BUILD_STATIC_LIB=ON -DLIBDEFLATE_BUILD_SHARED_LIB=OFF \
  -DLIBDEFLATE_BUILD_GZIP=OFF -DLIBDEFLATE_BUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags
cp -R examples/60-libdeflate-diagnostics/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers compress and decompress actual data and exit successfully only
if the bytes match. See the generated Linux
[Package.swift](../generated/libdeflate-diagnostics/Package.swift).

```sh
python3 tests/verify-examples.py --case libdeflate-diagnostics --check-snapshots
```
