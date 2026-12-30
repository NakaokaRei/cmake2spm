# Infer installed C++ headers from TinyXML-2's package-root include path

[TinyXML-2 10.0.0](https://github.com/leethomason/tinyxml2/tree/10.0.0) builds
a C++ library from its repository root, publishes that root as its CMake
include directory, and explicitly installs only `tinyxml2.h`. SwiftPM
requires public headers to be below the target directory, so the root
cannot be used directly as `publicHeadersPath`.

The converter proves the installed archive and listed header ownership,
copies the exact public header into a separate directory, retains the
original compile include path and C++ standard, and lets SwiftPM generate
the module map.

Requires CMake 4.5+, Swift 6.2+, and a native C++ compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/leethomason/tinyxml2/tar.gz/refs/tags/10.0.0 -o "$work/tinyxml2.tar.gz"
echo "3bdf15128ba16686e69bce256cc468e76c7b94ff2c7f391cc5ec09e40bff3839  $work/tinyxml2.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/tinyxml2.tar.gz" -C "$work"
./build/cmake2spm "$work/tinyxml2-10.0.0" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -Dtinyxml2_BUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 -DCMAKE_CXX_EXTENSIONS=OFF \
  --omit-flag=-fvisibility=hidden --omit-flag=-fvisibility-inlines-hidden
cat "$work/staged/Package.swift"
cp -R examples/45-tinyxml2-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

- [C++17 generated manifest](../generated/tinyxml2-installed-cpp17/Package.swift)
- [C++20 generated manifest](../generated/tinyxml2-installed-cpp20/Package.swift)

To use C++20, set `CMAKE_CXX_STANDARD=20` in the converter command and
`cxxLanguageStandard: .cxx20` in the consumer manifest. The C++ consumer
parses an XML element and the Swift consumer uses the library through
Swift's C++ interoperability.

```sh
python3 tests/verify-examples.py --case tinyxml2-installed-cpp17 --case tinyxml2-installed-cpp20 --check-snapshots
```
