# Infer installed source headers from cJSON

[cJSON v1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) lists cJSON.h
as a target source and explicitly installs it, but does not publish an
interface include directory. The converter proves the installed archive and
header belong to the same CMake directory and exports cJSON.h automatically.
The evaluated absolute installation destination is interpreted relative to
CMake's installation prefix. The native math library linkage is retained.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19 -o "$work/cjson.tar.gz"
echo "7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562  $work/cjson.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/cjson.tar.gz" -C "$work"
./build/cmake2spm "$work/cJSON-1.7.19" --stage-dir "$work/staged" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_SHARED_LIBS=OFF \
  -DENABLE_CJSON_TEST=OFF -DENABLE_CUSTOM_COMPILER_FLAGS=OFF \
  --omit-flag=-fvisibility=hidden
cat "$work/staged/Package.swift"
cp -R examples/42-cjson-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated manifest](../generated/cjson-installed-headers/Package.swift)
contains an actual public header directory instead of an empty module map.
Both consumers parse a JSON array and check its value.

```sh
python3 tests/verify-examples.py --case cjson-installed-headers --check-snapshots
```
