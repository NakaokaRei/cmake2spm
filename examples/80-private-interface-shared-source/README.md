# PRIVATE INTERFACE forwarding with a shared static dependency

The internal `Implementation` wrapper links `HashFacade` and `JsonFacade`.
Both branches use the same real xxHash v0.8.3 static library, while
`JsonFacade` also uses cJSON v1.7.19 through `JsonParser`.
The generated package contains one xxhash target. All dependencies are
PRIVATE; neither upstream headers nor intermediate headers become public.
A repeated explicit root or a root also reached through another branch is
still rejected.

From the repository root, with CMake 4.5+ and SwiftPM:

```sh
work="$(mktemp -d)"
cp -R examples/80-private-interface-shared-source/SDK "$work/"
python3 examples/79-private-interface-source-graph/prepare.py "$work/SDK"
./build/cmake2spm "$work/SDK" SDK --headers include --forward-private-interfaces \
  -DCMAKE_BUILD_TYPE=SwiftPM -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  --omit-flag=-fvisibility=hidden \
  --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$work/staged"
swift build --package-path "$work/staged"
python3 tests/verify-examples.py --case private-interface-shared-source --check-snapshots
```

See [Package.swift](SDK/Package.swift). The original CMake executable
and independent C and Swift clients each return 42 in Debug and Release,
using actual xxHash and cJSON calls.
