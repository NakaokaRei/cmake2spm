# Unused native zlib import

Some CMake projects discover optional dependencies for multiple modules
during configuration, even if a particular build never links them. This
example calls CMake's `find_package(ZLIB REQUIRED MODULE)` but the static
`PlainLibrary` target has no link to `ZLIB::ZLIB`. cmake2spm does not run
the automatic native zlib probe for an unused imported target, or add a
zlib linker setting. Actual named dependencies still require the existing
native import validation.

Requires CMake 4.5+, SwiftPM and the native zlib development package
(`zlib1g-dev` on Ubuntu, or the Xcode macOS SDK).

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/89-unused-native-zlib-import/SDK --stage-exclude Package.swift --stage-dir "$work/staged"
cp -R examples/89-unused-native-zlib-import/Consumer "$work/"
swift run --package-path "$work/Consumer" -c debug SwiftConsumer
swift run --package-path "$work/Consumer" -c release CConsumer
```

[Generated Package.swift](SDK/Package.swift) contains no zlib linkage.
The integration test checks exact generated output, an unused import with
a hook-sensitive CMake graph, and independent Swift and C consumers in
Debug and Release with CMake unavailable.

```sh
python3 tests/verify-unused-native-zlib.py
```
