# libuv: infer the module header and library

[libuv 1.51.0](https://github.com/libuv/libuv/tree/v1.51.0) has a public
`include/uv.h` entry header, with platform-selective includes. Its public
directory also contains operating-system-specific headers that cannot all
be parsed on Linux. The inferred SwiftPM umbrella-directory module map
would try to import them. Infer the single top-level `uv.h` entry from its
literal include graph while preserving the entire include directory.

This example requires native Linux, Git, CMake and Swift. Preserved
compiler flags are represented by unsafeFlags, so the generated package
is a local path dependency.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.51.0 https://github.com/libuv/libuv.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 5152db2cbfeb5582e9c27c5ea1dba2cd9e10759b
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DLIBUV_BUILD_SHARED=OFF -DLIBUV_BUILD_TESTS=OFF -DLIBUV_BUILD_BENCH=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --preserve-compiler-flag=-fno-strict-aliasing --preserve-compiler-flag=-fvisibility=hidden \
  --auto-module-header
cp -R examples/70-libuv-module-header/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

With the shared, test and benchmark targets disabled, the converter
discovers the sole static library `uv_a`. Alternatively, supply the target
name `uv_a` after the source path. For explicit header selection, also
replace `--auto-module-header` with `--auto-headers --module-header uv.h`.
All three produce identical staged files except the package display name.

See the actual targetless [Package.swift](targetless/Package.swift)
and [module.modulemap](targetless/include/module.modulemap),
or the [named conversion](Package.swift).
Both consumers initialize an event loop, fire a timer once and close the
loop; success is indicated by exit status zero. CMake is not used during
the independent SwiftPM builds.

```sh
python3 tests/verify-examples.py --case libuv-module-header --check-snapshots
```
