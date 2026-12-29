# Infer configure-generated public headers from libogg

Unmodified [libogg v1.3.6](https://github.com/xiph/ogg/tree/v1.3.6) declares
`include/ogg/config_types.h` from its configure directory as a target source.
CMake evaluates the source `include` and build `include` directories as
public includes. Ordinary product discovery verifies the existing generated
header and its build include, mirrors it into the staged source tree, and
merges the two public include paths without requiring the caller to name the
header. No build utility is executed.

Requires CMake 4.5+, Swift 6.2+, a C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/xiph/ogg/tar.gz/refs/tags/v1.3.6 -o "$work/ogg.tar.gz"
echo "95b643da661155d79db9de2fca55daed3a8d491039829def246aacb3d9201c81  $work/ogg.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/ogg.tar.gz" -C "$work"
./build/cmake2spm "$work/ogg-1.3.6" \
  --stage-dir "$work/staged" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=SwiftPM
cat "$work/staged/Package.swift"
cp -R examples/34-libogg/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Selecting `ogg --auto-configured-headers` explicitly is also supported and produces
identical staged files. Both independent consumers pack and recover the same bit values. The
[generated manifest](../generated/libogg-configured-headers/Package.swift)
contains the two C sources and one public include directory. The generated
header remains inside that directory instead of being added as a source
file or located at an absolute machine-specific build path.

```sh
python3 tests/verify-examples.py --case libogg-configured-headers --check-snapshots
```
