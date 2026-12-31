# Split public-header and implementation directories

A single static C library is defined in `src/lib/CMakeLists.txt` and its
public header installation is declared separately in `include/CMakeLists.txt`.
Both directories configure headers in the binary root. Only the installed
public headers are exported; the private configuration remains a compile
input. The converter verifies the actual CMake target, installation rules
and direct configure outputs without running installation or build commands.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/62-split-installed-directories/SDK --stage-dir "$work/staged"
cp -R examples/62-split-installed-directories/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both independent consumers verify the result 42 and public constant 40.
See the generated [Package.swift](../generated/split-installed-directories/Package.swift)
and [public config](../generated/split-installed-directories/SwiftPMHeaders/SplitDirectoryHeaders/api_config.h).
This bounded layout supports direct local configure/install declarations
and one static C library, not arbitrary custom CMake code.

```sh
python3 tests/verify-examples.py --case split-installed-directories --check-snapshots
```
