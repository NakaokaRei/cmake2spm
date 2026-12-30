# Configure-generated C source and public header

This standalone CMake library creates its C source and public header
during configuration, then lists both as inputs to the static library.
The converter infers the exact configure-generated files used by CMake,
retains the C source for SwiftPM to compile and exports only the header.

```sh
./build/cmake2spm examples/39a-configured-c-source/SDK \
  --stage-dir /tmp/configured-source-package
```

See the [generated Package.swift](../generated/configured-c-source/Package.swift),
[configured C source](../generated/configured-c-source/generated/sdk.c) and
[configured header](../generated/configured-c-source/generated/sdk.h).
The equivalent explicit flags are `--generated-source generated/sdk.c`,
`--generated-header generated/sdk.h` and `--export-header generated/sdk.h`
with the selected target `ConfiguredSourceSDK`.
No build-time generator is executed.

```sh
python3 tests/verify-examples.py --case configured-c-source --check-snapshots
```

The test compares native CMake configure output to the staged files,
checks preview and explicit conversion, rejects unexpected inputs and
runs independent C/Swift consumers in Debug/Release.
