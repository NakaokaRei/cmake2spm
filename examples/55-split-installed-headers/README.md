# Separate public header installers

This standalone C99 static library installs a checked-in public header and a
configure-generated public header using two separate `install(FILES ...)`
commands. Both use the same include destination. The converter combines the
evaluated exact header lists, stages the generated header, and exports both
through a dedicated SwiftPM public header directory. It does not run install
or copy unrelated build files.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/55-split-installed-headers/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/55-split-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers check the value 42 and the exported macro. See the actual
[Package.swift](../generated/split-installed-headers/Package.swift) and
[configured header](../generated/split-installed-headers/SwiftPMHeaders/SplitHeaders/config.h).

The explicit equivalent is:

```sh
./build/cmake2spm examples/55-split-installed-headers/SDK SplitHeaders \
  --generated-header config.h --export-header api.h --export-header config.h \
  --stage-dir "$work/explicit"
```

Different destinations, duplicate or optional header entries, and modified
converter probe metadata are rejected.

```sh
python3 tests/verify-examples.py --case split-installed-headers --check-snapshots
```
