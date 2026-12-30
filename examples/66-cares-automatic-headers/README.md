# c-ares: automatic installed-header discovery

[c-ares 1.34.5](https://github.com/c-ares/c-ares/tree/v1.34.5) defines its
static C library and public header installation in separate directories.
CMake also writes a source-list script, configures public and private
headers, and produces packaging metadata. The converter now accounts
for these evaluated inputs without explicit target or header names.
The caller still selects the static-only configuration and opts in
to omission of the supported diagnostic flags.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.34.5 https://github.com/c-ares/c-ares.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = d3a507e920e7af18a5efb7f9f1d8044ed4750013
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DCARES_STATIC=ON -DCARES_SHARED=OFF -DCARES_BUILD_TOOLS=OFF -DCARES_BUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags
cp -R examples/66-cares-automatic-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The independent consumers create, serialize and parse a DNS query
offline, verifying the identifier, name, type and class. See the
actual Linux [Package.swift](../generated/cares-automatic-headers/Package.swift).
The CMake configure-selected headers reflect the current host; this
example does not claim a cross-platform generated configuration.

```sh
python3 tests/verify-examples.py --case cares-automatic-headers --check-snapshots
```
