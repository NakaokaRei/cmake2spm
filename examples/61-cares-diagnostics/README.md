# c-ares: configured headers and diagnostic flags

[c-ares 1.34.5](https://github.com/c-ares/c-ares/tree/v1.34.5) uses
CMake configure tests and installs its public headers from a separate
directory. This Linux example selects the static library, explicitly
stages the generated public and implementation headers, and uses
`--omit-standard-flags` to leave supported diagnostics to SwiftPM rather
than listing every warning flag. Automatic installed-header discovery
for this layout is not required by the example.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.34.5 https://github.com/c-ares/c-ares.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = d3a507e920e7af18a5efb7f9f1d8044ed4750013
./build/cmake2spm "$work/upstream" c-ares --module-name c_ares --stage-dir "$work/staged" \
  -DCARES_STATIC=ON -DCARES_SHARED=OFF -DCARES_BUILD_TOOLS=OFF -DCARES_BUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --generated-header ares_build.h --generated-header ares_config.h \
  --export-header include/ares.h --export-header include/ares_nameser.h \
  --export-header include/ares_dns.h --export-header include/ares_dns_record.h \
  --export-header include/ares_version.h --export-header ares_build.h
cp -R examples/61-cares-diagnostics/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers create, serialize and parse a DNS query locally, with no
network request. They check the decoded identifier, name, type and class.
See the actual Linux [Package.swift](../generated/cares-diagnostics/Package.swift).

```sh
python3 tests/verify-examples.py --case cares-diagnostics --check-snapshots
```
