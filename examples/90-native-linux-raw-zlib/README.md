# Native Linux raw zlib link

Some CMake projects link an absolute library path instead of a named
imported target. This example gets the evaluated native `libz.so` path
from CMake's FindZLIB target and privately links that path. cmake2spm
verifies it resolves to the same native ELF shared object as the evaluated
Linux compiler search, then emits the Linux-scoped `.linkedLibrary("z", .when(platforms: [.linux]))`.
A custom archive, copied shared object, external symlink, alternate
toolchain/search path, or unproven relationship is not substituted.

Supported here: Linux x86_64 or arm64 with GNU-compatible native toolchain,
CMake 4.5+, SwiftPM and the zlib development package. This example is not
a macOS or iOS conversion.

```sh
work="$(mktemp -d)"
cmake2spm examples/90-native-linux-raw-zlib/SDK --stage-exclude Package.swift --stage-dir "$work/staged"
cp -R examples/90-native-linux-raw-zlib/Consumer "$work/"
swift run --package-path "$work/Consumer" -c debug SwiftConsumer
swift run --package-path "$work/Consumer" -c release CConsumer
```

[Generated Package.swift](SDK/Package.swift) contains no machine-specific
archive path. The independent C and Swift clients each round-trip a
message through zlib and expect 42, without CMake.

```sh
python3 tests/verify-native-linux-raw-zlib.py
```
