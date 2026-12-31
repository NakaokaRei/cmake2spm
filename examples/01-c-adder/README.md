# C library with one public header

`CAdder/CMakeLists.txt` defines one static C target:

- Source: `CAdder/src/adder.c`
- Public headers: `CAdder/include/`
- Private compile definition: `ADDER_BIAS=1`

The [generated Package.swift](CAdder/Package.swift) preserves
these settings. SwiftPM compiles the library from source.

## Build the checked-in package

From the repository root, SwiftPM can build the checked-in generated manifest directly:

```sh
swift build --package-path examples/01-c-adder/CAdder
```

## Convert and run

On macOS or Linux, build cmake2spm from the repository root as described in
the [examples index](../README.md). With CMake 4.5+, target and public-header
discovery are automatic:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/01-c-adder/CAdder --stage-exclude Package.swift --stage-dir "$work/CAdder"
cat "$work/CAdder/Package.swift"
```

For CMake 4.2–4.4, select the target and headers explicitly instead, using a
new work directory:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/01-c-adder/CAdder CAdder --headers include --stage-exclude Package.swift --stage-dir "$work/CAdder"
```

Build the package and run the separate Swift consumer:

```sh
swift build --package-path "$work/CAdder"
cp -R examples/01-c-adder/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug Consumer
swift run --package-path "$work/Consumer" -c release Consumer
```

Both consumer configurations print `42`.

## Reproduce CI

```sh
python3 tests/verify-examples.py --case c-adder --check-snapshots \
  --output "$(mktemp -d)/example"
```

This checks the explicit conversion and automatic Quick Start, and runs the
consumer in Debug and Release without CMake available during its build.
