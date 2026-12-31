# PRIVATE INTERFACE forwarding of local static libraries

The C++20 library `SDK` links `Implementation` privately. The headerless CMake
INTERFACE target forwards three distinct project-owned static leaves, First,
Second and Third. The generated package depends on the three compiled targets
without publishing the wrapper or the private leaf headers. The C++ example
uses ordinary headers and disables CMake C++ named-module scanning; named
module dependencies are not converted.

Requires CMake 4.5+ and SwiftPM on macOS or Linux. From the repository root:

```sh
out="$(mktemp -d)/SDK"
./build/cmake2spm examples/78-private-interface-source-leaves/SDK SDK \
  --headers top/include --forward-private-interfaces \
  --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$out"
swift build --package-path "$out"
python3 tests/verify-examples.py --case private-interface-source-leaves --check-snapshots
```

The [generated Package.swift](SDK/Package.swift) is committed here. The runner
compares the original CMake executable and independent C++ and Swift clients in
Debug and Release after removing CMake from the generated package. All must
return 42; the C++ client also checks that the private leaf headers do not leak.
The wrapper cannot add compile requirements, be public, repeat a dependency,
or explicitly forward a root also reached through another branch. Nested PRIVATE source branches are
covered in the [recursive example](../79-private-interface-source-graph/README.md).

## Real OSS variant: xxHash v0.8.3

The [OSS variant](OSS/CMakeLists.txt) forwards the original pinned xxHash
static library and a local C helper through the same PRIVATE INTERFACE target.
Its [generated manifest](OSS/Package.swift) retains the original xxHash target
and source. The upstream source is not committed; the acquisition script verifies
the exact archive SHA-256.

```sh
work="$(mktemp -d)"
cp -R examples/78-private-interface-source-leaves/OSS "$work/"
python3 examples/77-executable-xxhash-chain/prepare.py "$work/OSS"
./build/cmake2spm "$work/OSS" SDK --headers include --forward-private-interfaces \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-exclude Package.swift --stage-exclude SwiftPMHeaders \
  --stage-dir "$work/staged"
swift build --package-path "$work/staged"
python3 tests/verify-examples.py --case private-interface-xxhash-leaves --check-snapshots
```

The CMake and independent SwiftPM C/Swift clients run the real XXH32 algorithm
on `abc`, check its expected hash and call the private local helper. The
C client verifies that neither xxHash nor the helper's headers are exposed.
