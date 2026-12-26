# Runtime data

`RuntimeData/CMakeLists.txt` defines a static C library that reads a preset
from a file path and installs the preset into `share/runtime-data/presets`.
CMake does not change how the library finds it.

The converter creates an additional SwiftPM product, `RuntimeDataResources`,
which packages the file and provides the generated resource accessor.
Inspect [Package.swift](../generated/runtime-data/Package.swift) and
[Resources.swift](../generated/runtime-data/Resources.swift).

## Convert and run

On macOS or Linux, build cmake2spm from the repository root using the
[examples index](../README.md). Use CMake 4.2+.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/04-runtime-data/RuntimeData RuntimeData \
  --headers include --resource data/presets/default.txt --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/04-runtime-data/Consumer "$work/Consumer"
swift run --package-path "$work/Consumer" -c debug Consumer
swift run --package-path "$work/Consumer" -c release Consumer
```

The Swift app locates the nested file using the resource module and passes
the absolute path to `runtime_data_read_preset`. The C source never
assumes the working directory or installation prefix. Both builds print
`42`.

## Reproduce CI

```sh
python3 tests/verify-examples.py --case runtime-data --check-snapshots \
  --output "$(mktemp -d)/example"
```

The runner additionally executes from an unrelated working directory and
blocks CMake during the SwiftPM consumer builds.
