# Preserve compiler flags for local packages

The C99 library sets `-fno-strict-aliasing` and `-fvisibility=hidden`.
The converter normally rejects unmapped compiler flags. For an explicitly
selected standalone static library, the opt-in keeps those exact flags
from the evaluated CMake compile command in SwiftPM's `.unsafeFlags`.

**Local use only:** SwiftPM rejects versioned dependency products containing
unsafe flags, even when the Git repository is local. This is not a method
for creating a distributable versioned package.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/56a-local-compiler-flags/SDK LocalFlags --headers include \
  --preserve-compiler-flag=-fno-strict-aliasing \
  --preserve-compiler-flag=-fvisibility=hidden --stage-exclude Package.swift --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/56a-local-compiler-flags/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers check 42 via a local path dependency. See the actual
[Package.swift](SDK/Package.swift).
The CI test also verifies that a local versioned Git dependency is rejected.

```sh
python3 tests/verify-examples.py --case local-compiler-flags --check-snapshots
```

## Build the checked-in package

```sh
swift build --package-path examples/56a-local-compiler-flags/SDK
```
