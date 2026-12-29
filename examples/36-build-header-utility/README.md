# Build-time generated header from a named CMake utility

`GeneratedSDK` declares a custom command that writes
`generated/version.h` in the CMake build directory. Its C implementation
includes the generated header but only the ordinary C API is public.
A direct `add_dependencies` relationship and the generated header source
provide the File API evidence.

Build the converter from the repository root. Then opt in to running the
trusted utility, without manually listing its output:

```sh
./build/cmake2spm examples/36-build-header-utility/SDK GeneratedSDK \
  --headers include --build-header-utility generate_version \
  --stage-dir /tmp/generated-sdk
```

The equivalent explicit command uses
`--build-header generate_version=generated/version.h`.
Without an explicit utility option, conversion refuses to execute the generator.
Both opt-in commands retain exactly the build-generated header in the staged package
without modifying the input source tree. The
[generated Package.swift](../generated/build-header-utility/Package.swift)
and [generated header](../generated/build-header-utility/generated/version.h)
are committed as snapshots. SwiftPM compiles the C implementation directly;
it does not need CMake or execute the original generator.

```sh
python3 tests/verify-examples.py --case build-header-utility --check-snapshots
```

This also compares the native CMake output, validates explicit and inferred
utility output equivalence, rejects unproven utility requests and exercises
independent C and Swift consumers in Debug and Release.
