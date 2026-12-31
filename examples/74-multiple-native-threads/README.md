# Independent static products sharing native Threads

Two independent static C++ libraries use the same root FindThreads
import. WorkerA privately links Threads::Threads and WorkerB publicly
links it. On native Linux/glibc 2.34+ the exact executable probe
and each direct empty imported edge are verified separately.
No artificial pthread flag is emitted.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/74-multiple-native-threads/SDK \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$work/staged"
cp -R examples/74-multiple-native-threads/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

Alternatively specify WorkerA WorkerB after the CMake source path.
Both consumers call C-compatible functions from the two C++ products;
each launches a native thread and the two results sum to 42.
See [Package.swift](SDK/Package.swift).
Requires native Linux/glibc 2.34+, CMake 4.5+ and Swift.

```sh
python3 tests/verify-examples.py --case multiple-native-threads --check-snapshots
```

The checked-in manifest is also directly buildable with SwiftPM without a
CMake configure step. On native Linux, run `swift build --package-path examples/74-multiple-native-threads/SDK`.
