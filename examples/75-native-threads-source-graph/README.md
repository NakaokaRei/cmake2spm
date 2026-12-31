# Native Threads on a source dependency leaf

WorkerA publicly links the CMake built-in Threads::Threads import.
WorkerB privately links WorkerA and calls it. Native Linux/glibc 2.34+
can prove the threads executable check needs no extra compile or linker
settings. The converter verifies the empty native link on
the leaf; the ordinary source dependency remains in the generated package.
The SDKNonleaf variant also directly links Threads from WorkerB, at its
own separately proven CMake link site. WorkerB then runs its own native
thread as well as calling WorkerA.

To expose WorkerB only, use:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/75-native-threads-source-graph/SDK WorkerB --auto-headers \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$work/staged"
cp -R examples/75-native-threads-source-graph/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

Both call WorkerB, which calls WorkerA and receives a result from a real
thread. The answer must be 42. The generated
[Package.swift](Package.swift)
contains WorkerA as a target, not a public product.

To expose both CMake static libraries automatically, use:

```sh
all_work="$(mktemp -d)"
./build/cmake2spm examples/75-native-threads-source-graph/SDK \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$all_work/staged"
cp -R examples/75-native-threads-source-graph/ConsumerAll "$all_work/Consumer"
swift run --package-path "$all_work/Consumer" CppConsumer
swift run --package-path "$all_work/Consumer" SwiftConsumer
```

The [all-products Package.swift](all/Package.swift)
keeps the source dependency and makes both libraries independently
available. It automatically selects target-scoped header layout: the
implementation target is hidden, WorkerA has an independent facade, and
WorkerB uses the copied target-local private headers. The Swift all-products
consumer enables C++ interoperability for the generated C++ module maps. These consumers verify each product's result. No CMake is used
for the SwiftPM builds. Requires native Linux/glibc 2.34+, CMake 4.5+ and Swift.

For the non-leaf variant, replace the source directory SDK with SDKNonleaf
in either command above. Its actual generated [selected](variants/nonleaf/Package.swift)
and [all-products](variants/nonleaf/all/Package.swift)
manifests retain the same scoped graph.

```sh
python3 tests/verify-examples.py --case native-threads-source-graph --case native-threads-nonleaf --check-snapshots
```

The SDKDeep variant adds WorkerC, which privately links WorkerB and has its
own distinct Threads link. Each library runs a thread. The selected consumer
gets 43 from WorkerC; the all-products consumer also checks 19 and 42 from
WorkerA and WorkerB respectively. CMake reports the transitive build
dependencies at the direct source link site.

```sh
deep_work="$(mktemp -d)"
./build/cmake2spm examples/75-native-threads-source-graph/SDKDeep WorkerC --auto-headers \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$deep_work/staged"
cp -R examples/75-native-threads-source-graph/ConsumerDeep "$deep_work/Consumer"
swift run --package-path "$deep_work/Consumer" CppConsumer
swift run --package-path "$deep_work/Consumer" SwiftConsumer
python3 tests/verify-examples.py --case native-threads-deep --check-snapshots
```

[Selected Package.swift](variants/deep/Package.swift) and
[all-products Package.swift](variants/deep/all/Package.swift)
are generated from the actual evaluated graph.
