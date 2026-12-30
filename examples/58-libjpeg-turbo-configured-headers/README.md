# libjpeg-turbo: public and private configure-generated headers

Unmodified [libjpeg-turbo 3.1.2](https://github.com/libjpeg-turbo/libjpeg-turbo/tree/3.1.2)
uses ordinary private compile include directories for its static C library.
CMake installs four public headers and generates additional private headers
for the compiler. The converter uses evaluated install metadata and bounded
configure trace evidence (including local packaging scripts); it exports
only the public header set and preserves private generated inputs.

This Linux fixture selects the static libjpeg API, with SIMD, tools, and the
upstream regression suite disabled. It is deliberately a limited
configuration, not a claim to support every libjpeg-turbo build.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch 3.1.2 https://github.com/libjpeg-turbo/libjpeg-turbo.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 4e151a4ad91001b3aa8c2ece2205c15f487ce320
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_SIMD=OFF \
  -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITH_TURBOJPEG=OFF -DCMAKE_BUILD_TYPE=SwiftPM
cat "$work/staged/Package.swift"
cp -R examples/58-libjpeg-turbo-configured-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers perform an actual JPEG compression/decompression round-trip.
The C bridge includes the standard headers that upstream's `jpeglib.h`
requires before inclusion; Swift imports the bridge. A direct Swift import
of the upstream headers does not supply those typedef prerequisites. See the actual Linux
[Package.swift](../generated/libjpeg-turbo-configured-headers/Package.swift).

```sh
python3 tests/verify-examples.py --case libjpeg-turbo-configured-headers --check-snapshots
```
