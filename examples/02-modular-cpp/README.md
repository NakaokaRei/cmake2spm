# Modular C++ library

`CMakeLists.txt` defines two static targets in C++17:

```text
ModularCPP ── PRIVATE ── math-engine
```

`ModularCPP` exposes a C-compatible public API through `include/`.
`math-engine` is an implementation dependency. The
[generated Package.swift](./Package.swift) compiles
both targets from source (the dependency is named `math_engine`).

## Build the checked-in package

From the repository root, SwiftPM can build the checked-in generated manifest directly:

```sh
swift build --package-path examples/02-modular-cpp
```

## Convert and run

On macOS or Linux, use CMake 4.2+ and build cmake2spm from the repository
root, following the [examples index](../README.md).

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/02-modular-cpp ModularCPP \
  --headers include --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
swift build --package-path "$work/staged"
```

The verification runner prepares a separate Swift executable using
`import ModularCPP` and `precondition(modular_answer() == 42)`:

```sh
out="$(mktemp -d)/example"
python3 tests/verify-examples.py --case modular-cpp --check-snapshots --output "$out"
swift run --package-path "$out/modular-cpp/Consumer" -c debug Consumer
```

Successful execution has no output and exits normally. CI builds and runs
the consumer in Debug and Release with CMake blocked.
