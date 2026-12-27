# Automatically discovered FetchContent source

The project builds two independent C libraries, Alpha and Beta, each
privately linking the same pinned cJSON source dependency. The CMake project
already specifies its own compiler and legacy-policy choices. No converter
dependency map, target name, FetchContent flag, or compiler-flag override is
needed for this supported graph.

```text
Alpha ── PRIVATE ──┐
                   ├── cJSON (FetchContent)
Beta  ── PRIVATE ──┘
```

Build cmake2spm using CMake 4.5 or newer as described in
the [examples index](../README.md). On macOS or Linux, run from the
repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/11-automatic-fetchcontent/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/11-automatic-fetchcontent/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The converter first uses CMake's normal dependency resolution. For this
supported graph it verifies pinned acquisition and an equivalent offline
source configuration. It does not force an installed dependency to be
downloaded from source. Internet access is needed for conversion, not for
building the staged Swift package.

The [generated Package.swift](../generated/automatic-fetchcontent/Package.swift)
contains Alpha and Beta products, with one internal cJSON target. Both
consumers check 42 and 43. For explicit acquisition and offline local source
instructions, see [09-multiple-fetchcontent](../09-multiple-fetchcontent/README.md).

```sh
python3 tests/verify-examples.py --case automatic-fetchcontent --check-snapshots
```
