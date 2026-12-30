# C standard header prelude for direct Swift import

The upstream libjpeg-turbo 3.1.2 public header `jpeglib.h` deliberately
requires callers to include standard headers defining `size_t` and
`FILE` first. Without that context, direct Swift Clang module import
fails. The converter does not edit upstream headers or guess their
prerequisites.

For exact C public exports, specify the required standard headers using
the repeatable `--public-header-prelude` option. The staged package
contains a generated umbrella header and module map.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch 3.1.2 https://github.com/libjpeg-turbo/libjpeg-turbo.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 4e151a4ad91001b3aa8c2ece2205c15f487ce320
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_SIMD=OFF \
  -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITH_TURBOJPEG=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  --public-header-prelude stddef.h --public-header-prelude stdio.h
cp -R examples/59-public-header-prelude/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The Swift consumer directly imports `jpeg_static` and checks the version
macro and a C API result, as well as running the independent JPEG round-trip
consumer. This Linux fixture uses the same limited, SIMD-disabled build
as [example 58](../58-libjpeg-turbo-configured-headers/README.md).

Actual generated [Package.swift](../generated/libjpeg-turbo-public-prelude/Package.swift),
[umbrella header](../generated/libjpeg-turbo-public-prelude/SwiftPMHeaders/jpeg_static/_cmake2spm_public.h)
and [module map](../generated/libjpeg-turbo-public-prelude/SwiftPMHeaders/jpeg_static/module.modulemap).

```sh
python3 tests/verify-examples.py --case libjpeg-turbo-public-prelude --check-snapshots
```
