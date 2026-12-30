# Infer installed public headers for cJSON and cJSON Utils

[cJSON v1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) can build
two static libraries in the same CMake source directory. Each lists and
installs its own header. The Utils library links cJSON publicly, and its
public header includes `cJSON.h`. Neither declares an interface include
directory.

The converter attributes each explicit installed header group to its unique
listed source owner, checks both archive installers and the direct public
link, and stages separate SwiftPM header directories. SwiftPM generates the
module maps. Consumers of the Utils product can also use the cJSON dependency.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19 -o "$work/cjson.tar.gz"
echo "7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562  $work/cjson.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/cjson.tar.gz" -C "$work"
./build/cmake2spm "$work/cJSON-1.7.19" --stage-dir "$work/staged" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_SHARED_LIBS=OFF \
  -DENABLE_CJSON_TEST=OFF -DENABLE_CUSTOM_COMPILER_FLAGS=OFF \
  -DENABLE_CJSON_UTILS=ON --omit-flag=-fvisibility=hidden
cat "$work/staged/Package.swift"
cp -R examples/44-cjson-installed-graph/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

- [Both products](../generated/cjson-installed-graph/Package.swift)
- [Utils product with cJSON dependency](../generated/cjson-installed-graph/utils/Package.swift)
- [cJSON product alone](../generated/cjson-installed-graph/base/Package.swift)

To select one product, add `cjson_utils` or `cjson` after the source path.
The same C and Swift consumer checks the Utils library's JSON Pointer API.

```sh
python3 tests/verify-examples.py --case cjson-installed-graph --check-snapshots
```
