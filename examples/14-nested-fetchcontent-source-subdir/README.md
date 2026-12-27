# Nested target beneath a FetchContent source subdirectory

This local C source fixture has no root CMakeLists.txt in the dependency.
The project declares `SOURCE_SUBDIR cmake`, and that CMakeLists.txt calls
`add_subdirectory(lib)`. The real library target lives in `cmake/lib` with
a corresponding nested dependency binary directory.

```text
NestedSDK ── PRIVATE ── TinyValue
                         vendor/tiny/cmake/lib/CMakeLists.txt
```

Build cmake2spm as described in the [examples index](../README.md).
On macOS or Linux, run from the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/14-nested-fetchcontent-source-subdir/SDK \
  --fetchcontent-source tiny_vendor=vendor/tiny --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/14-nested-fetchcontent-source-subdir/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The dependency already exists locally; no download is required. Since the CMake declaration
already identifies the project-local source directory, the simpler command

    ./build/cmake2spm examples/14-nested-fetchcontent-source-subdir/SDK --stage-dir "$work/default"

also produces the same package. The explicitly supplied local source is useful
when overriding a FetchContent source location. Its canonical
source and binary subdirectory suffixes must agree. Arbitrary unrelated custom
binary directories and generated inputs are not inferred. Both consumers check
42 while TinyValue remains an internal target.

See the [generated manifest](../generated/nested-fetchcontent-source-subdir/Package.swift)
and run the example check:

```sh
python3 tests/verify-examples.py --case nested-fetchcontent-source-subdir --check-snapshots
```
