# PRIVATE fetched SYSTEM include directories

TestSDK is a C++17 static library that privately links the real pinned
GoogleTest v1.14.0 source. The CMake project disables the optional pthread
support and gMock. Its evaluated target is nested under the dependency's
`googletest` source/build directories, and its interface include directories
are marked SYSTEM by upstream.

```text
TestSDK ── PRIVATE ── gtest (FetchContent)
                        └─ SYSTEM INTERFACE include roots
```

Build cmake2spm with CMake 4.5 or newer as described in the
[examples index](../README.md). On macOS or Linux:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/15-fetched-system-includes/SDK \
  --stage-dir "$work/staged" -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-standard-flags --omit-flag=-Wundef \
  --omit-flag=-Wno-error=dangling-else --omit-flag=-fexceptions \
  --omit-flag=-Wno-missing-field-initializers \
  --treat-fetched-system-includes-as-normal
cat "$work/staged/Package.swift"
cp -R examples/15-fetched-system-includes/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

The explicit SYSTEM-include option allows only include roots proven to belong
to a direct PRIVATE fetched source target, and emits ordinary SwiftPM
`headerSearchPath` settings. SYSTEM-specific diagnostic behavior and lookup
relative to toolchain system paths are not preserved. The converter checks
ordinary-before-system ordering, rejects unrelated system directories, and
does not use unsafe flags. Review the tradeoff before enabling this option.

The [generated manifest](../generated/fetched-system-includes/Package.swift)
keeps gtest internal. Both consumers check 42 and cannot use the private
GoogleTest headers. The project is compiled from the staged sources without
CMake. Conversion without the explicit SYSTEM-include option is rejected. The
wrapper explicitly links the Unix math library on gtest, so a Swift link
driver does not rely on the C++ compiler's implicit libm.

```sh
python3 tests/verify-examples.py --case fetched-system-includes --check-snapshots
```
