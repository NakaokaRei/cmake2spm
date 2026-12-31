# Nested PRIVATE INTERFACE forwarding

The SDK privately links an INTERFACE wrapper, which in turn links nested
INTERFACE wrappers that forward the actual static source targets.
The generated package omits the wrappers and retains each concrete library
exactly once. The source branches share pinned xxHash v0.8.3; cJSON v1.7.19
is also used by the parser. No PUBLIC propagation or binary mapping is
implied, and wrapper-specific usage requirements are not supported.

From the repository root, with CMake 4.5+ and SwiftPM:

```sh
work="$(mktemp -d)"
cp -R examples/81-nested-private-interface-source/SDK "$work/"
python3 examples/79-private-interface-source-graph/prepare.py "$work/SDK"
./build/cmake2spm "$work/SDK" SDK --headers include --forward-private-interfaces \
  --private-interfaces -DCMAKE_BUILD_TYPE=SwiftPM -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  --omit-flag=-fvisibility=hidden \
  --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$work/staged"
swift build --package-path "$work/staged"
python3 tests/verify-examples.py --case nested-private-interface-source --check-snapshots
```

See [Package.swift](SDK/Package.swift). Both the original CMake and
independent C and Swift consumers run actual library calls in Debug and Release.
The wrappers must be ordinary project-owned INTERFACE targets with matching
compile and link evidence, no extra usage requirements, no cycles and no
repeated explicitly forwarded root.
