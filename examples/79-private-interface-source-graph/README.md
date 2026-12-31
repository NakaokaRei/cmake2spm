# PRIVATE INTERFACE forwarding of recursive static source graphs

`SDK` privately links a CMake INTERFACE target named `Implementation`, which
forwards two independent local static source branches:

- `HashFacade → xxhash` (xxHash v0.8.3)
- `JsonFacade → JsonParser → cjson` (cJSON v1.7.19)

All nested source links are PRIVATE. cJSON's direct native math link is
retained in the generated SwiftPM target. The wrapper is not a target in
SwiftPM and the implementation headers remain private. The converter proves
the evaluated compile, link and build dependencies recursively; it rejects
public nested links, unknown links, cycles and an explicit root also reached
through another branch. Shared transitive dependencies are covered in
[example 80](../80-private-interface-shared-source/README.md).

Requires CMake 4.5+ and SwiftPM on macOS/Linux. From the repository root:

```sh
work="$(mktemp -d)"
cp -R examples/79-private-interface-source-graph/SDK "$work/"
python3 examples/79-private-interface-source-graph/prepare.py "$work/SDK"
./build/cmake2spm "$work/SDK" SDK --headers include --forward-private-interfaces \
  -DCMAKE_BUILD_TYPE=SwiftPM -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  --omit-flag=-fvisibility=hidden \
  --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$work/staged"
swift build --package-path "$work/staged"
python3 tests/verify-examples.py --case private-interface-source-graph --check-snapshots
```

See the [generated manifest](SDK/Package.swift). The preparation script
validates both pinned upstream archive SHA-256 checksums. The CMake compatibility
setting is needed by the older upstream cJSON build; the explicit visibility
flag omission uses SwiftPM's own compilation behavior.

Independent C and Swift consumers call the original XXH32 and cJSON APIs
through the SDK and return 42 in Debug and Release, comparing against the
original CMake executable. The C client and intermediate sources check that
private transitive headers are not visible.
