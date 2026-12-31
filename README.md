# cmake2spm

**Experimental.** Generate a Swift package from a supported C or C++ target
in an existing CMake project. cmake2spm reads the build settings CMake resolves
for one configuration. Swift Package Manager (SwiftPM) then compiles the C or
C++ code without invoking CMake.

## Why build from source instead of shipping a binary?

Many C++ projects already use CMake to define their targets, dependencies, and
build settings. Recreating all of that by hand in a `Package.swift` can make
shipping a prebuilt binary the simpler option. Consumers don't have to compile
the library, and they can still step through its code when they have the
matching source and debug symbols. A binary can also be a better fit when the
source can't be distributed or the project uses unsupported CMake features.

When SwiftPM builds the library from source, consumers can edit the C++ code
and test the change with the same SwiftPM build, without rebuilding and
replacing a separate binary. cmake2spm generates a `Package.swift` for supported targets
from the build settings CMake has already resolved. Maintainers can keep the
existing CMake build without having to rebuild and redistribute a separate
artifact for every supported platform and architecture whenever the library
changes. Test the generated package on each platform you intend to support.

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

With either binary and **CMake 4.5+**, generate and build the bundled CAdder
package without naming the target or its public headers:

```sh
out="$(mktemp -d)/CAdder"
"$tool" examples/01-c-adder/CAdder --stage-exclude Package.swift --stage-dir "$out"
swift build --package-path "$out"
```

With **CMake 4.2–4.4**, select the target and headers explicitly instead:

```sh
out="$(mktemp -d)/CAdder"
"$tool" examples/01-c-adder/CAdder CAdder --headers include --stage-exclude Package.swift --stage-dir "$out"
swift build --package-path "$out"
```

The bundled [CAdder Package.swift](examples/01-c-adder/CAdder/Package.swift) is checked in and can also be built directly with SwiftPM. The exclusion above leaves the original manifest untouched while regenerating a fresh package.

To see the names CMake configured for a project, use `--list-targets`.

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
