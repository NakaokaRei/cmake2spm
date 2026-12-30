# Infer libcbor's installed directory and configure-generated headers

[libcbor v0.14.0](https://github.com/PJK/libcbor/tree/v0.14.0) builds its
static C library in a child CMake directory. It installs `cbor.h`, all
`*.h` under its `cbor/` source directory, and two configure-generated
headers from distinct build include roots.

The converter corroborates the CMake File API directory installer with the
exact generated header-only install rule, then stages the installed header
tree and the two generated headers without executing CMake install or a
build-time generator. It preserves the original local include search paths
and the header namespace.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/PJK/libcbor/tar.gz/refs/tags/v0.14.0 -o "$work/libcbor.tar.gz"
echo "a8c1516e741562cf95aa4479c64916c3d4d2623e24fdc35e414e2320e7300aae  $work/libcbor.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/libcbor.tar.gz" -C "$work"
./build/cmake2spm "$work/libcbor-0.14.0" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DWITH_TESTS=OFF -DWITH_EXAMPLES=OFF -DSANITIZE=OFF \
  -DCMAKE_C_STANDARD=17 -DCMAKE_BUILD_TYPE=SwiftPM --omit-flag=-pedantic
cat "$work/staged/Package.swift"
cp -R examples/47-libcbor-installed-directory/Consumer "$work/"
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

See the [generated manifest](../generated/libcbor-installed-directory/Package.swift).
Both consumers decode a CBOR integer. The supported install-directory form
is limited to the exact `FILES_MATCHING PATTERN "*.h"` rule; other filters,
unproven build files, and competing target owners are not inferred.

```sh
python3 tests/verify-examples.py --case libcbor-installed-directory --check-snapshots
```

Since `cbor.h` and the `cbor/` header directory are siblings, SwiftPM cannot
infer its usual umbrella header layout. The converter writes an explicit
[module.modulemap](../generated/libcbor-installed-directory/SwiftPMHeaders/cbor/module.modulemap)
for precisely the exported headers, without rewriting the upstream files.
