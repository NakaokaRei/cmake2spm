# Infer an unlisted configure-generated header in libyaml

Unmodified [libyaml 0.2.5](https://github.com/yaml/libyaml/tree/2c891fc7a770e8ba2fec34fc6b545c672beb37e6)
uses configure_file to write include/config.h without listing the header as a
target source. The static yaml target declares both source and build include
directories. Ordinary product discovery verifies the evaluated root
configure_file call and the build include contents, rather than requiring the
user to know the generated header path or select a target.

Requires CMake 4.5+, Swift 6.2+, and a C compiler. From the repository root:

```sh
work="$(mktemp -d)"
commit=2c891fc7a770e8ba2fec34fc6b545c672beb37e6
curl -fsSL "https://codeload.github.com/yaml/libyaml/tar.gz/$commit" -o "$work/yaml.tar.gz"
echo "77987051b6f5bee8ba472f1efbe0053663a58d8d3e7a2f0f4a27d178adbf8844  $work/yaml.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/yaml.tar.gz" -C "$work"
./build/cmake2spm "$work/libyaml-$commit" \
  --stage-dir "$work/staged" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_BUILD_TYPE=SwiftPM
cat "$work/staged/Package.swift"
cp -R examples/37-libyaml/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Explicitly selecting yaml with --auto-configured-headers produces the same
staged files. Both consumers verify the library version and parse a YAML mapping. See the
[generated manifest](../generated/libyaml-configure-trace/Package.swift)
and [configure-generated header snapshot](../generated/libyaml-configure-trace/config.h).
The trace itself is discarded; it is not part of the generated package.

```sh
python3 tests/verify-examples.py --case libyaml-configure-trace --check-snapshots
```
