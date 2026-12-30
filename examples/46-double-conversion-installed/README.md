# Preserve the installed C++ header namespace and normalize the target name

[double-conversion v3.4.0](https://github.com/google/double-conversion/tree/v3.4.0)
defines a static C++ target named `double-conversion`, searches its
repository root, and installs twelve headers to `include/double-conversion`.
The converter verifies the installed header group, preserves the relative
public include path `double-conversion/...`, and normalizes an automatically
selected target name to `double_conversion` for SwiftPM.

Requires CMake 4.5+, Swift 6.2+, and a native C++ compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/google/double-conversion/tar.gz/refs/tags/v3.4.0 -o "$work/double-conversion.tar.gz"
echo "42fd4d980ea86426e457b24bdfa835a6f5ad9517ddb01cdb42b99ab9c8dd5dc9  $work/double-conversion.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/double-conversion.tar.gz" -C "$work"
./build/cmake2spm "$work/double-conversion-3.4.0" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_CXX_EXTENSIONS=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  --preserve-native-link-libraries
cat "$work/staged/Package.swift"
cp -R examples/46-double-conversion-installed/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

The [automatic Linux manifest](../generated/double-conversion-installed/auto-linux/Package.swift)
retains the native Linux math linkage; macOS uses its native libSystem.
To generate the [portable named manifest](../generated/double-conversion-installed/Package.swift)
with an explicit Linux-only link setting instead, add
`double-conversion --auto-headers --module-name double_conversion --link-library m@linux`
after the source path and omit `--preserve-native-link-libraries`.

Both consumers parse a decimal number through the original C++ library. The
Swift test calls it through a small consumer-owned C ABI bridge; the generated
library itself contains no wrapper.

```sh
python3 tests/verify-examples.py --case double-conversion-installed --check-snapshots
```
