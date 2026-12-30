# libxml2: automatic namespaced installed headers

[libxml2 2.14.6](https://github.com/GNOME/libxml2/tree/v2.14.6) installs
its C headers below a namespaced directory and configures a matching
public version header plus a private configuration header. The converter
uses the evaluated source and build include roots, explicit installed
header membership and direct configure trace to preserve the namespace.
The native math link is retained. Configured package metadata and the
installed helper script are not staged as source inputs.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v2.14.6 https://github.com/GNOME/libxml2.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = d23960a130c5bb82779c9405fbbf85e65fb3c57c
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DLIBXML2_WITH_PROGRAMS=OFF -DLIBXML2_WITH_TESTS=OFF \
  -DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_ICONV=OFF -DLIBXML2_WITH_MODULES=OFF \
  -DLIBXML2_WITH_THREADS=OFF -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags --omit-flag=-fPIC
cp -R examples/68-libxml2-automatic-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both independent consumers parse XML and evaluate XPath with a result of
42. See the generated Linux [Package.swift](../generated/libxml2-automatic-headers/Package.swift).
This is a selected static configuration, not blanket support for every
libxml2 feature or cross-platform configured header.

```sh
python3 tests/verify-examples.py --case libxml2-automatic-headers --check-snapshots
```
