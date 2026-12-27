# FetchContent with a CMake source subdirectory

HashSDK privately links xxHash v0.8.3, acquired from a pinned archive. The
upstream checkout has no root CMakeLists.txt; CMake configures its
`cmake_unofficial` subdirectory via `SOURCE_SUBDIR`. The compiled source and
public header are in the dependency root.

```text
HashSDK ── PRIVATE ── xxhash
                       └─ cmake_unofficial/CMakeLists.txt
```

Build cmake2spm with CMake 4.5 or newer as described in
the [examples index](../README.md). From the repository root on macOS or Linux:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/13-fetchcontent-source-subdir/SDK \
  --stage-dir "$work/staged" -DCMAKE_BUILD_TYPE=SwiftPM
cat "$work/staged/Package.swift"
cp -R examples/13-fetchcontent-source-subdir/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The converter preserves the verified dependency root separately from its
CMake source subdirectory and emits one private xxHash compilation target.
The `SwiftPM` CMake configuration is an explicit project choice here; SwiftPM
selects its own Debug or Release configuration. Both consumers compare the
hash of an empty input to the expected value. Relative parent traversal or
absolute source subdirectory overrides are rejected in automatic acquisition.

See the [generated manifest](../generated/fetchcontent-source-subdir/Package.swift)
and the reproducible check:

```sh
python3 tests/verify-examples.py --case fetchcontent-source-subdir --check-snapshots
```

Explicit `--auto-fetchcontent` and an existing local source checkout with
`--fetchcontent-source hash_vendor=DIR` also support this evaluated subdirectory.
The directory must be inside the input project; the CMake target must come
from the staged dependency's actual build directory.
