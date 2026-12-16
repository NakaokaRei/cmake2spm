# Runtime data

This C library reads a preset from a file path. CMake describes where to
install the preset; it does not change how the library finds it.

To see the generated SwiftPM package and run the separate Swift consumer,
use this command from the repository root after building cmake2spm:

```sh
python3 tests/verify-examples.py --case runtime-data --output /tmp/cmake2spm-runtime
cat /tmp/cmake2spm-runtime/runtime-data/staged/Package.swift
```

The converter is invoked with `--resource data/presets/default.txt`. It
creates `RuntimeDataResources` alongside the C product. The Swift app
locates the nested file using that module and passes the absolute path to
`runtime_data_read_preset`. The C source never assumes the process's
working directory or an installation prefix. Both Debug and Release
should print `42`.
