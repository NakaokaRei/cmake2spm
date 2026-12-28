# Multiple compiled libraries in a single FetchContent source tree

An existing local fetched source contains two nested static libraries.
Outer PUBLIC-links Inner, while the local SDK privately links Outer.

```text
SDK ── PRIVATE ── Outer ── PUBLIC ── Inner
                  └── same fetched source tree ──┘
```

Build cmake2spm with CMake 4.5 or newer as described in the
[examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/21-multiple-targets-fetchcontent/SDK \
  --fetchcontent-source tiny_vendor=vendor/tiny --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/21-multiple-targets-fetchcontent/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Only SDK is a public product. The two compiled fetched targets retain
their evaluated source ownership and dependency relationship. Neither
exports its implementation headers to an SDK consumer. Both consumers
verify 42.

See the [generated manifest](../generated/multiple-targets-fetchcontent/Package.swift). See the [GoogleMock/GoogleTest example](../22-multiple-targets-gmock/README.md) for the same compiled-target relationship using a real pinned archive.

```sh
python3 tests/verify-examples.py --case multiple-targets-fetchcontent --check-snapshots
```
