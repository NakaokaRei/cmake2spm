# Infer json-c's installed and private configure-generated headers

The pinned [json-c 0.19 release](https://github.com/json-c/json-c/tree/json-c-0.19-20260627)
uses the project root and CMake build root as include directories.
Configure generates `json.h` and `json_config.h` for installation, and
`config.h` for private compilation. The last header is not listed as a
CMake target source.

The converter verifies the installed header group and the actual expanded
CMake configure trace. It stages the private configuration header without
exporting it, keeps the evaluated native math link, and normalizes the
hyphenated target name to `json_c`. Only a fully validated, local,
configure-only layout is inferred; no build generator or install is run.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/json-c/json-c/tar.gz/refs/tags/json-c-0.19-20260627 -o "$work/json-c.tar.gz"
echo "f17a6d7d265cf840dfd8f0f46a606d98c6b5b26dc7cfe27275d1546a213086c8  $work/json-c.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/json-c.tar.gz" -C "$work"
./build/cmake2spm "$work/json-c-json-c-0.19-20260627" --stage-dir "$work/staged" \
  --stage-exclude tests -DBUILD_TESTING=OFF -DBUILD_APPS=OFF -DBUILD_SHARED_LIBS=OFF \
  -DDISABLE_WERROR=ON -DDISABLE_EXTRA_LIBS=ON -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_DISABLE_FIND_PACKAGE_Doxygen=ON --omit-standard-flags \
  --omit-flag=-ffunction-sections --omit-flag=-fdata-sections --omit-flag=-fPIC \
  --omit-flag=-Wno-error=deprecated-declarations --omit-flag=-Wno-shorten-64-to-32
cat "$work/staged/Package.swift"
cp -R examples/49-json-c-traced-private-header/Consumer "$work/"
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

The [generated manifest](../generated/json-c-traced-private-header/Package.swift)
retains only compiled C sources and the installed public header set. Both
consumers parse a JSON object and retrieve its nested integer.

```sh
python3 tests/verify-examples.py --case json-c-traced-private-header --check-snapshots
```
