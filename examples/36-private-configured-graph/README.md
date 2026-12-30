# Configure-generated private headers in a nested static source graph

`Root` privately links `Middle`, which privately links `Leaf`. Each lower
library declares its own configure-generated private header in a separate
build include directory. Ordinary staged conversion identifies the actual
acyclic PRIVATE static dependency graph and mirrors both headers; no header
or utility option is required, and no build-time generator is run. Only the
selected root is published.

Requires CMake 4.5+, Swift 6.2+, a C compiler. From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/36-private-configured-graph/SDK Root --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/36-private-configured-graph/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers expect 42 and the independent C consumer checks that the
private implementation headers are not visible. The [generated manifest](../generated/private-configured-graph/Package.swift)
keeps all three compilation targets but only one public product. The private
[Leaf module map](../generated/private-configured-graph/SwiftPMHeaders/Leaf/module.modulemap)
and [Middle module map](../generated/private-configured-graph/SwiftPMHeaders/Middle/module.modulemap)
remain empty. Explicitly selecting both `--generated-header` paths produces
identical staged files. Unlisted build inputs or generated PUBLIC headers
are not inferred by this mode.

```sh
python3 tests/verify-examples.py --case private-configured-graph --check-snapshots
```

## Publish all three products instead

Omit the target name to publish `Root`, `Middle`, and `Leaf` together:

```sh
./build/cmake2spm examples/36-private-configured-graph/SDK --stage-dir "$work/all"
cat "$work/all/Package.swift"
cp -R examples/36-private-configured-graph/ConsumerAll "$work/"
swift run --package-path "$work/ConsumerAll" SwiftConsumer
swift run --package-path "$work/ConsumerAll" CConsumer
```

The [all-products generated manifest](../generated/private-configured-graph/all/Package.swift)
keeps each public include directory separate. Both consumers explicitly select
all products and check 42, 41, and 40.

## Mix PUBLIC and PRIVATE links

Copy the fixture and change only the Root-to-Middle link to PUBLIC:

```sh
cp -R examples/36-private-configured-graph/SDK "$work/mixed-source"
sed 's/target_link_libraries(Root PRIVATE Middle)/target_link_libraries(Root PUBLIC Middle)/'   "$work/mixed-source/CMakeLists.txt" > "$work/mixed-source/new.cmake"
mv "$work/mixed-source/new.cmake" "$work/mixed-source/CMakeLists.txt"
./build/cmake2spm "$work/mixed-source" Root --stage-dir "$work/mixed"
cat "$work/mixed/Package.swift"
cp -R examples/36-private-configured-graph/ConsumerMixed "$work/"
swift run --package-path "$work/ConsumerMixed" SwiftConsumer
swift run --package-path "$work/ConsumerMixed" CConsumer
```

The [mixed manifest](../generated/private-configured-graph/mixed/Package.swift)
publishes only Root, exposes the ordinary Middle public header, and retains
the private Leaf dependency and per-target configure-generated headers.
