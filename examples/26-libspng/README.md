# libspng with automatically resolved native libraries

[libspng v0.7.4](https://github.com/randy408/libspng/tree/fb768002d4288590083a476af628e51c3f1d47cd)
is an independent PNG encoder/decoder. Its existing CMake project defines
`spng_static`, which privately links `ZLIB::ZLIB` from `FindZLIB` and the
native math library `m`. This example uses the upstream CMakeLists.txt
without modifications. Disable the alternative shared library and sample
executable through the upstream options.

Requires CMake 4.5+, a native zlib installation (for example, Ubuntu's
`zlib1g-dev` or the macOS SDK), SwiftPM, and Python 3.12+.

```sh
work="$(mktemp -d)"
commit=fb768002d4288590083a476af628e51c3f1d47cd
curl --fail --location "https://codeload.github.com/randy408/libspng/tar.gz/$commit" \
  -o "$work/libspng.tar.gz"
printf '%s  %s\n' 'd656813290d70a750b69e768323ff3b3875adf8c2e8c2fdb4e57ca1467abf86a' \
  "$work/libspng.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/libspng.tar.gz" -C "$work"

./build/cmake2spm "$work/libspng-$commit" --stage-dir "$work/staged" \
  -DSPNG_SHARED=OFF -DBUILD_EXAMPLES=OFF
cp -R examples/26-libspng/Consumer "$work/"
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

Alternatively, select the static CMake target explicitly and leave all of the
upstream configuration options at their defaults. Its generated manifest
is identical:

```sh
./build/cmake2spm "$work/libspng-$commit" spng_static --print-manifest
```

If CMake prefers a non-SDK zlib installation on macOS, append
`-DZLIB_INCLUDE_DIR=<macOS SDK>/usr/include` and
`-DZLIB_LIBRARY_RELEASE=<macOS SDK>/usr/lib/libz.tbd` to the conversion
command, where the SDK path is obtained from
`xcrun --sdk macosx --show-sdk-path`. Use a fresh stage directory.

The [generated manifest](../generated/libspng-native-zlib/Package.swift)
preserves the target's C99 dialect and `SPNG_STATIC` compile definition,
and links `z` followed by `m`. The C consumer encodes and decodes a synthetic
RGBA pixel; the Swift consumer independently decodes a PNG and checks all
four channels. The underlying native libraries are not vendored or
version-pinned by SwiftPM.

```sh
python3 tests/verify-examples.py --case libspng-native-zlib --check-snapshots
```
