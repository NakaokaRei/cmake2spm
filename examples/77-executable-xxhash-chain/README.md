# Executable with a six-library source chain including xxHash

This example uses the actual xxHash v0.8.3 CMake project, pinned by archive SHA-256. A command-line tool links five local C libraries through separate subdirectories; the first library calls the upstream xxHash implementation. All six static libraries are built from source by SwiftPM. The original CMake target graph is not modified.

Requires CMake 4.5+, SwiftPM, Python 3.12+, and access to the pinned archive. From the repository root:

```sh
work="$(mktemp -d)"
cp -R examples/77-executable-xxhash-chain/SDK "$work/sdk"
python3 examples/77-executable-xxhash-chain/prepare.py "$work/sdk"
./build/cmake2spm "$work/sdk" DeepTool --executable -DCMAKE_BUILD_TYPE=SwiftPM \
  --stage-dir "$work/package"
swift run --package-path "$work/package" DeepTool
# 42
```

The `SwiftPM` CMake configuration avoids xxHash's configuration-specific flags. The [generated manifest](Output/Package.swift) and module maps are committed; the verified archive is not. The SHA-256 and pinned download URL are in `prepare.py`. An existing identical archive can also be passed with `--archive`.

```sh
python tests/verify-examples.py --case executable-xxhash-chain --check-snapshots
```

The verifier builds and runs the CMake and generated SwiftPM executable in Debug and Release. The xxHash call verifies the known hash of `abc`; each local layer increments the result to `42`.
