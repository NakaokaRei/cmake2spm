# Infer an unlisted configure-generated header

CMake evaluates a top-level `configure_file` call, then compiles a C
library that includes the resulting build-directory header. The header
is not listed in `add_library` or `target_sources`. The converter uses
the actual expanded configure trace and the compiler's include
directory to prove the input, without copying the trace or running any
build utility.

```sh
./build/cmake2spm examples/37a-unlisted-configured-header/SDK \
  --stage-dir /tmp/trace-sdk
```

The same output can be generated using an explicit target and
`--auto-configured-headers`, or by supplying
`--headers include --generated-header generated/config.h`.

Review the [generated Package.swift](../generated/unlisted-configured-header/Package.swift)
and [configured header](../generated/unlisted-configured-header/generated/config.h).
The test compares native CMake output, checks default and explicit
conversion and preview equivalence, rejects ambiguous or overwritten
headers, and runs independent C and Swift consumers without CMake.

```sh
python3 tests/verify-examples.py --case unlisted-configured-header --check-snapshots
```
