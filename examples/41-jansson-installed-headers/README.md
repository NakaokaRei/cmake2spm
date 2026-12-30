# Infer installed public headers from Jansson

[Jansson v2.14.1](https://github.com/akheron/jansson/tree/v2.14.1) is a C JSON library.
Its configure step creates public and private header directories, copies its
source public header, and installs exactly two public headers. It does not
declare public CMake include directories on the static target. The converter
uses the evaluated install list, verifies the copied header byte-for-byte,
and stages the listed private configuration header without exporting it.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/akheron/jansson/tar.gz/refs/tags/v2.14.1 -o "$work/jansson.tar.gz"
echo "979210eaffdffbcf54cfc34d047fccde13f21b529a381df26db871d886f729a4  $work/jansson.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/jansson.tar.gz" -C "$work"
./build/cmake2spm "$work/jansson-2.14.1" --stage-dir "$work/staged" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DJANSSON_BUILD_DOCS=OFF \
  -DJANSSON_WITHOUT_TESTS=ON -DJANSSON_BUILD_SHARED_LIBS=OFF \
  -DJANSSON_EXAMPLES=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-flag=-Wno-format-truncation --omit-flag=-fPIC --omit-standard-flags
cat "$work/staged/Package.swift"
cp -R examples/41-jansson-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated manifest](../generated/jansson-installed-headers/Package.swift)
retains both evaluated compile include directories but exposes only
jansson.h and jansson_config.h. No CMake install or native generator is invoked.
Both consumers parse a JSON object and check its integer value.

```sh
python3 tests/verify-examples.py --case jansson-installed-headers --check-snapshots
```
