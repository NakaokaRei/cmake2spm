# GoogleMock and GoogleTest from one pinned source

TestSDK privately links two actual compiled C++17 static libraries from
the same GoogleTest v1.14.0 archive. GoogleMock publicly depends on
GoogleTest inside that snapshot.

```text
TestSDK ── PRIVATE ── gmock ── PUBLIC ── gtest
    └───── PRIVATE ────────────────────┘
```

Both libraries come from one FetchContent declaration and are compiled
only once. Use CMake 4.5 or newer and build cmake2spm as described
in the [examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/22-multiple-targets-gmock/SDK \
  --stage-dir "$work/staged" -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-standard-flags --omit-flag=-Wundef \
  --omit-flag=-Wno-error=dangling-else --omit-flag=-fexceptions \
  --omit-flag=-Wno-missing-field-initializers \
  --treat-fetched-system-includes-as-normal
cat "$work/staged/Package.swift"
cp -R examples/22-multiple-targets-gmock/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

The explicit options match the project's evaluated compile flags and
allow a narrowly proven conversion of fetched SYSTEM directories into
ordinary SwiftPM header search paths. Identical GoogleTest directories
published by two directly linked targets belong to the same verified
snapshot. GoogleMock also declares those directories inside that
snapshot; its direct peer publishes the identical SYSTEM roots. The
option does not preserve SYSTEM-specific diagnostics or lookup relative
to toolchain system paths. Unverified, unrelated or external include
directories are not accepted.

The [generated manifest](../generated/fetched-multitarget-gmock/Package.swift)
has one public product, TestSDK, and two internal source targets. Both
consumers verify 42 without accessing the private GoogleMock/GoogleTest
headers. The Swift consumer enables C++ interoperability.

```sh
python3 tests/verify-examples.py --case fetched-multitarget-gmock --check-snapshots
```

The wrapper explicitly links Unix libm on the shared gtest target so Swift
and other link drivers can use the C++ library without relying on implicit
C++ compiler link requirements.
