# Executable with a static-library chain

A C tool and a C++17 variant depend on four ordinary static libraries, `ChainTool → One → Two → Three → Four`. Each library calls its immediate dependency, so the final link needs all four. The converter verifies the archive identities and order that CMake resolved. It does not infer branching graphs or external link inputs.

Requires CMake 4.5+ and SwiftPM on macOS or Linux. From the repository root, with `./build/cmake2spm` already built:

```sh
out="$(mktemp -d)/chain"
./build/cmake2spm examples/76-executable-source-chain/Tool ChainTool --executable \
  --stage-exclude Package.swift --stage-exclude SwiftPMHeaders --stage-dir "$out"
swift run --package-path "$out" ChainTool
# 42
```

The [C manifest](Tool/Package.swift) and [C++17 manifest](ToolCpp/Package.swift) are committed with the examples. Substitute `ToolCpp` for `Tool` in the command to try C++17. To discover every product rather than only the executable, omit `ChainTool --executable`. The runner also verifies the [all-products manifest](variants/all/Package.swift):

```sh
python tests/verify-examples.py --case executable-source-chain --case executable-source-chain-all --case executable-source-chain-cpp --check-snapshots
```

All cases build and run the original CMake executable and the generated SwiftPM executable in Debug and Release, without invoking CMake in the SwiftPM builds. The expected output is `42`.
