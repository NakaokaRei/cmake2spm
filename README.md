# cmake2spm

**Experimental.** Generate a source-based SwiftPM package from a supported C or
C++ target in an existing CMake project. cmake2spm reads the build model CMake
resolves for one configuration. SwiftPM then builds the generated package
without invoking CMake.

## Why cmake2spm?

Use a C or C++ library from Swift when the upstream project ships CMake files
but no `Package.swift`. Keep CMake for existing users and generate a SwiftPM
package that builds the original sources instead of distributing a prebuilt
binary for each supported platform and architecture. Consumers can debug or
patch the library source directly. [When to use it](docs/getting-started.md#when-is-it-useful)
covers when a prebuilt binary may be a better fit.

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
