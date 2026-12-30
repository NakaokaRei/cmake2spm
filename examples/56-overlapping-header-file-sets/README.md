# A header in PUBLIC and PRIVATE HEADERS file sets

A static C library declares `Public.h` in both HEADERS file sets, and
`Private.h` only in the PRIVATE set. Both use the same include directory.
CMake installs the PUBLIC header only. The converter uses the full
`fileSetIndexes` membership and direct source declarations, not only
the latest `fileSetIndex`, and exports the same public header whether
the PRIVATE or PUBLIC set was declared last. The private header remains
available when compiling the implementation.

Requires CMake 4.5+, Swift 6.2+, and a C compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/56-overlapping-header-file-sets/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/56-overlapping-header-file-sets/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers check 42. The private macro cannot be imported by Swift.
Use `-DREVERSE_FILE_SETS=ON` for the other declaration order (a fresh
staging directory is required). See the
[generated Package.swift](../generated/overlapping-header-file-sets/Package.swift)
and [exported public header](../generated/overlapping-header-file-sets/SwiftPMHeaders/MembershipSDK/Public.h).

```sh
python3 tests/verify-examples.py --case overlapping-header-file-sets --check-snapshots
```
