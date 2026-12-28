# Pinned Git acquisition with a CMake source subdirectory

HashSDK privately links xxHash v0.8.3 from a full commit-pinned HTTPS
Git checkout. The upstream repository's CMake entry is
`cmake_unofficial`, declared with `SOURCE_SUBDIR`. The actual compiled
source is at the root of the fetched checkout.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/24-normal-git-source-subdir/SDK \
  --stage-dir "$work/staged" -DCMAKE_BUILD_TYPE=SwiftPM
cat "$work/staged/Package.swift"
cp -R examples/24-normal-git-source-subdir/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The project pins commit `e626a72bc2321cd320e953a0ccf1584cad60f363`
and explicitly disables submodules. The command requires CMake 4.5 or
newer and Git; it does not specify a dependency name or acquisition
option. cmake2spm verifies the clean checkout, source entry and actual
target graph before staging without Git metadata. Its
[generated manifest](../generated/normal-pinned-git-subdir/Package.swift)
matches the manifest of the [archive variant](../13-fetchcontent-source-subdir/README.md).
Both independent consumers verify the expected hash of an empty input.

```sh
python3 tests/verify-examples.py --case normal-pinned-git-subdir --check-snapshots
```
