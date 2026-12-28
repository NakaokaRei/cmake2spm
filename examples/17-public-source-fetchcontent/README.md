# PUBLIC link between local products with a PRIVATE fetched dependency

Two C source libraries form a public dependency graph. Alpha privately uses
the pinned cJSON source, and Beta publicly links Alpha. Beta's public header
includes Alpha's public header and exposes the `AlphaValue` type.

```text
Beta ── PUBLIC ── Alpha ── PRIVATE ── cJSON
```

Build cmake2spm with CMake 4.5 or newer as described in the
[examples index](../README.md). From the root directory on macOS or Linux:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/17-public-source-fetchcontent/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/17-public-source-fetchcontent/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" AlphaConsumer
```

No dependency map, target selection, or acquisition flag is needed. The
[generated manifest](../generated/public-source-fetchcontent/Package.swift)
publishes Alpha and Beta separately; cJSON is an internal compilation target
with an empty module map. The Beta-only consumers verify that the public
Alpha type is available and that the private cJSON API is not exposed.
The independent Alpha consumer returns 42; the Beta consumers verify 43.

This is the smallest supported local PUBLIC C graph: disjoint public
headers, no exported compiler settings, and a verified PRIVATE fetched
implementation. See the [dependency diamond](../18-public-fetchcontent-diamond/README.md)
for a larger graph. General local PRIVATE links and other exported compile requirements are
not inferred here. See the [C++ example](../19-public-fetchcontent-cpp/README.md)
for the equivalent C++17/C++20 graph.

```sh
python3 tests/verify-examples.py --case public-source-fetchcontent --check-snapshots
```
