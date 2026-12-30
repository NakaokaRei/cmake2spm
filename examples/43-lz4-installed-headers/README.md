# Export LZ4's installed headers from its nested CMake project

[LZ4 v1.10.0](https://github.com/lz4/lz4/tree/v1.10.0) keeps its CMake project
in `build/cmake` and its source/header files in `lib`. The evaluated
public include directory also contains implementation headers such as
`xxhash.h`, but CMake installs only four LZ4 public headers. The converter
uses that explicit install list and follows the literal local header
includes needed to import it. In particular, `lz4file.h` includes
`lz4frame_static.h`, which the CMake install list omits. The converter
exports that supporting header without exposing the unrelated `xxhash.h`.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/lz4/lz4/tar.gz/refs/tags/v1.10.0 -o "$work/lz4.tar.gz"
echo "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b  $work/lz4.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/lz4.tar.gz" -C "$work"
./build/cmake2spm "$work/lz4-1.10.0" --cmake-source build/cmake --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DLZ4_BUILD_CLI=OFF --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/43-lz4-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated manifest](../generated/lz4-installed-headers/Package.swift)
preserves the original C source list, namespace definition and implementation
include directory, while exposing only `lz4.h`, `lz4hc.h`,
`lz4frame.h`, `lz4file.h`, and its required `lz4frame_static.h`. Both consumers check compression and
decompression, and the C consumer also round-trips data through the
`lz4file.h` file API, without invoking CMake from SwiftPM.

```sh
python3 tests/verify-examples.py --case lz4-installed-headers --check-snapshots
```
