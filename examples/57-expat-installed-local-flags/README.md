# Expat installed public headers and local compiler flags

Unmodified [Expat 2.7.3](https://github.com/libexpat/libexpat/tree/R_2_7_3)
installs headers from `lib/` and the configure-generated `expat_config.h`
through separate commands. Its C99 target searches `lib/` and the CMake
binary root. The converter infers the exact installed header list without
requiring header paths, and accounts for proven configure metadata without
exporting unrelated build files.

Expat uses `-fno-strict-aliasing` and `-fvisibility=hidden`. The explicit
preservation option keeps these evaluated flags as `.unsafeFlags`.
**This example is for a local path dependency only:** SwiftPM rejects
versioned dependency products with unsafe flags. The verified snapshot and
CI case are Linux; other platforms may configure different inputs.

Requires Git, CMake 4.5+, Swift 6.2+, and a native C compiler.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch R_2_7_3 https://github.com/libexpat/libexpat.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 4575e52f83e0d6d7bd24939eab8952bbc7bc358f
./build/cmake2spm "$work/upstream/expat" expat --auto-headers --stage-dir "$work/staged" \
  -DEXPAT_SHARED_LIBS=OFF -DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_EXAMPLES=OFF \
  -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF -DEXPAT_BUILD_PKGCONFIG=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --preserve-compiler-flag=-fno-strict-aliasing \
  --preserve-compiler-flag=-fvisibility=hidden
cat "$work/staged/Package.swift"
cp -R examples/57-expat-installed-local-flags/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers parse XML and access the generated public configuration macro.
The explicit [module map](../generated/expat-installed-local-flags/SwiftPMHeaders/expat/module.modulemap) exposes the otherwise uncovered configured sibling header. See the actual Linux
[Package.swift](../generated/expat-installed-local-flags/Package.swift).
Generated configuration headers are compared against the explicit conversion
in CI rather than committed across platforms.

```sh
python3 tests/verify-examples.py --case expat-installed-local-flags --check-snapshots
```
