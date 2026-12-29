# Convert libpng with a configure-generated public header

This example uses unmodified upstream [libpng v1.6.44](https://github.com/pnggroup/libpng/tree/v1.6.44).
It builds `png_static` and links the destination's installed zlib (and libm
on Linux). CMake's prebuilt-header fallback (`AWK=OFF`) copies the upstream
`pnglibconf.h.prebuilt` into the configure directory. The empty `png_genfiles`
order-only utility is still present in the CMake graph. Explicitly combining
`--generated-header` with `--prebuilt-header` proves the exact staged header
and the direct utility dependency without running the utility. Install-only
symlink commands are disabled through libpng's own `SKIP_INSTALL_ALL` option.
Hardware optimizations are disabled here to keep this example focused on
source and header conversion. The configure-fallback route does not run a
build-time generator; a second explicit route below runs the real AWK utility.

## Run on native x86_64 Linux

Requires CMake 4.5+, Swift 6.2+, a C compiler and native zlib development headers.
From the repository root (after building cmake2spm):

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/pnggroup/libpng/tar.gz/refs/tags/v1.6.44 \
  -o "$work/libpng.tar.gz"
echo "0ef5b633d0c65f780c4fced27ff832998e71478c13b45dfb6e94f23a82f64f7c  $work/libpng.tar.gz" \
  | sha256sum -c -
tar -xzf "$work/libpng.tar.gz" -C "$work"
./build/cmake2spm "$work/libpng-1.6.44" png_static \
  --module-name PNG --export-header=png.h=png.h \
  --export-header=pngconf.h=pngconf.h --export-header=pnglibconf.h=pnglibconf.h \
  --generated-header=pnglibconf.h --prebuilt-header=png_genfiles=pnglibconf.h \
  --system-zlib --omit-standard-flags --stage-dir "$work/staged" \
  -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_FRAMEWORK=OFF -DPNG_TESTS=OFF \
  -DPNG_TOOLS=OFF -DPNG_HARDWARE_OPTIMIZATIONS=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DAWK=OFF -DSKIP_INSTALL_ALL=ON
cat "$work/staged/Package.swift"
cp -R examples/32-libpng/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The Swift consumer decodes a synthetic 1x1 RGBA PNG into `[42, 17, 99, 255]`;
the C consumer encodes and decodes the same pixels. Neither invokes CMake.
The [generated Linux manifest](../generated/libpng-configured-header-utility/Package.swift)
contains exactly libpng's selected C sources, its public header export, and
native zlib/libm linkage. The native architecture is evaluated by CMake, so
macOS has different hardware definitions and does not require separate libm
linkage. This snapshot is specific to the tested Linux configuration.

```sh
python3 tests/verify-examples.py --case libpng-configured-header-utility --check-snapshots
```

## Run the real AWK header generator

Instead of the configure-time fallback, use the same downloaded source and
select the two generated headers from libpng's evaluated `png_genfiles`
utility graph. `--build-header` runs trusted CMake utility code in a disposable
conversion source/build tree. It validates the utility graph and generated
rules, and does not compile `png_static` or package the utility intermediates.
Requires AWK (normally installed) and Ninja or Unix Makefiles.

```sh
CMAKE_GENERATOR=Ninja ./build/cmake2spm "$work/libpng-1.6.44" png_static \
  --module-name PNG --export-header=png.h=png.h \
  --export-header=pngconf.h=pngconf.h --export-header=pnglibconf.h=pnglibconf.h \
  --build-header=png_genfiles=pnglibconf.h --build-header=png_genfiles=pngprefix.h \
  --system-zlib --omit-standard-flags --stage-dir "$work/awk-staged" \
  -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_FRAMEWORK=OFF -DPNG_TESTS=OFF \
  -DPNG_TOOLS=OFF -DPNG_HARDWARE_OPTIMIZATIONS=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DSKIP_INSTALL_ALL=ON
cat "$work/awk-staged/Package.swift"
```

Since this upstream library declares both generated headers as CMake sources,
you can also replace the two `--build-header` arguments with
`--build-header-utility=png_genfiles`. The converter infers the exact same two
outputs and checks their unique utility rule ownership. Both methods use the
same committed manifest snapshot; the runner compares their actual staged
files byte-for-byte.

The [AWK-generated Linux manifest](../generated/libpng-build-header-utility/Package.swift)
is identical to the fallback manifest, but the actual `pnglibconf.h` now
records the configured zlib version (not the fallback's unknown value).
The private `pngprefix.h` is also generated. To run the independent consumers
against this alternative, prepare a fresh work directory and use `staged`
instead of `awk-staged` as the output directory, then run the consumer
commands above. The existing CMake input remains unmodified.

```sh
python3 tests/verify-examples.py --case libpng-build-header-utility --check-snapshots
```
