# libxml2: native Threads and math linkage

[libxml2 2.14.6](https://github.com/GNOME/libxml2/tree/v2.14.6) has
public headers under `include/libxml/`, a configure-generated public
`libxml/xmlversion.h`, and a private `config.h`. This Linux example
selects a static library without optional tools, bindings, iconv or dynamic
modules, but with threading enabled. On native Linux/glibc 2.34+, CMake
proves libc already provides pthreads, and the converter preserves the
separate native math library link without inventing any Threads flags. The converter infers the installed public header namespace and both
configure-generated headers automatically when their exact ownership is proven.
The warning policy is opted in, and position-independent-code flags are explicitly omitted for this static
source conversion. The evaluated native math link is preserved.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v2.14.6 https://github.com/GNOME/libxml2.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = d23960a130c5bb82779c9405fbbf85e65fb3c57c
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DLIBXML2_WITH_PROGRAMS=OFF -DLIBXML2_WITH_TESTS=OFF \
  -DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_ICONV=OFF -DLIBXML2_WITH_MODULES=OFF \
  -DLIBXML2_WITH_THREADS=ON -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags --omit-flag=-fPIC
cp -R examples/73-libxml2-native-threads/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both independent consumers verify thread support is enabled. The C consumer
creates two native threads that independently parse XML and evaluate an XPath
expression; the Swift consumer directly checks the same XML result of 42. See the actual automatic [Package.swift](automatic/Package.swift)
and the [explicit conversion](Package.swift).
The manifests differ only in the package display name. All staged
headers and other input files are byte-for-byte identical.

For explicit header selection, use a new output directory instead:

```sh
set --
for header in "$work"/upstream/include/libxml/*.h; do
    name="${header##*/}"
    set -- "$@" --export-header "include/libxml/$name=libxml/$name"
done
./build/cmake2spm "$work/upstream" LibXml2 --stage-dir "$work/explicit" \
  -DBUILD_SHARED_LIBS=OFF -DLIBXML2_WITH_PROGRAMS=OFF -DLIBXML2_WITH_TESTS=OFF \
  -DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_ICONV=OFF -DLIBXML2_WITH_MODULES=OFF \
  -DLIBXML2_WITH_THREADS=ON -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --omit-flag=-fPIC --generated-header config.h \
  --generated-header libxml/xmlversion.h --export-header libxml/xmlversion.h=libxml/xmlversion.h "$@"
```

```sh
python3 tests/verify-examples.py --case libxml2-native-threads --check-snapshots
```
