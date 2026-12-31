# libxml2: explicit namespaced public headers

[libxml2 2.14.6](https://github.com/GNOME/libxml2/tree/v2.14.6) has
public headers under `include/libxml/`, a configure-generated public
`libxml/xmlversion.h`, and a private `config.h`. This Linux example
selects a static library without optional tools, bindings, iconv, dynamic
modules, or threading. It explicitly preserves the public header namespace.
The warning policy is opted in, and position-independent-code flags are explicitly omitted for this static
source conversion. The evaluated native math link is preserved.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v2.14.6 https://github.com/GNOME/libxml2.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = d23960a130c5bb82779c9405fbbf85e65fb3c57c
set --
for header in "$work"/upstream/include/libxml/*.h; do
    name="${header##*/}"
    set -- "$@" --export-header "include/libxml/$name=libxml/$name"
done
./build/cmake2spm "$work/upstream" LibXml2 --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DLIBXML2_WITH_PROGRAMS=OFF -DLIBXML2_WITH_TESTS=OFF \
  -DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_ICONV=OFF -DLIBXML2_WITH_MODULES=OFF \
  -DLIBXML2_WITH_THREADS=OFF -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --omit-flag=-fPIC --generated-header config.h \
  --generated-header libxml/xmlversion.h --export-header libxml/xmlversion.h=libxml/xmlversion.h "$@"
cp -R examples/67-libxml2-namespaced-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both independent consumers parse XML and evaluate an XPath expression
whose result must be 42. See the actual Linux
[Package.swift](../generated/libxml2-namespaced-headers/Package.swift).

```sh
python3 tests/verify-examples.py --case libxml2-namespaced-headers --check-snapshots
```
