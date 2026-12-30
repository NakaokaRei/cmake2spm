# Unused native Threads configuration probe

This Linux example extends the [configured source list](../64-configured-source-list/README.md)
with a CMake `find_package(Threads REQUIRED)` call. The selected static
library does not link the imported interface. On the verified glibc
configuration the imported `Threads::Threads` target has no usage
requirements. cmake2spm checks the actual built-in FindThreads
provenance and the absence of selected-target dependencies; it does not
silently discard linked libraries or nonempty imported interfaces.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/65-unused-threads-probe/SDK --stage-dir "$work/staged"
cp -R examples/65-unused-threads-probe/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers verify the result 42 and public constant 40.
See the generated [Package.swift](../generated/unused-threads-probe/Package.swift).

```sh
python3 tests/verify-examples.py --case unused-threads-probe --check-snapshots
```
