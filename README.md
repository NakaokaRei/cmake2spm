# cmake2spm

**Experimental.** Generate a source-based SwiftPM package from a supported C or
C++ target in an existing CMake project. cmake2spm reads the build model CMake
resolves for one configuration. SwiftPM then builds the generated package
without invoking CMake.

## Why build from source instead of shipping a binary?

Many C++ projects already use CMake to define their targets, dependencies, and
build settings. Recreating all of that by hand in a `Package.swift` can be
enough work that shipping a prebuilt binary is the simpler option. It's also a
good fit when builds are slow, the source can't be distributed, or the project
relies on CMake features the converter doesn't support.

When you want a source package, cmake2spm uses the build settings CMake has
already resolved to generate a `Package.swift` for supported targets. Consumers
can then build with SwiftPM alone, step into the library's code in a debugger, or try
a local patch without waiting for a new binary. Maintainers don't need to
rebuild and redistribute a separate artifact for every supported platform
and architecture each time the library changes. The existing CMake build stays in place. Test the
generated package on each platform you intend to support.

## Quick start

From the repository root on macOS or Linux, build the converter with either
SwiftPM or CMake.

**Option A: SwiftPM**

```sh
swift build
tool=./.build/debug/cmake2spm
```

**Option B: CMake 4.2+ (default single-configuration build)**

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target cmake2spm
tool=./build/cmake2spm
```

With either binary, use CMake 4.2+ to convert the bundled CAdder example.
Then build the generated package with SwiftPM:

```sh
out="$(mktemp -d)/CAdder"
"$tool" examples/01-c-adder/CAdder --list-targets
"$tool" examples/01-c-adder/CAdder CAdder --headers include --stage-dir "$out"
swift build --package-path "$out"
```

Only convert CMake projects you trust: CMake runs project code during
configuration. The converter handles a [supported subset](docs/conversion.md#supported-subset),
not arbitrary CMake projects.

## Documentation

Start with the [documentation index](docs/README.md), or jump to the
[CLI reference](docs/cli-reference.md), [external dependencies](docs/dependencies.md),
[public headers](docs/headers.md), [generated files and resources](docs/generated-inputs.md),
or [tested OSS projects](docs/testing.md).

See [runnable examples](examples/README.md) for complete C, C++, XCFramework
and resource examples.

## License

[MIT](LICENSE). Vendored dependencies retain their own licenses.
