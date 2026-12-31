# PRIVATE native Threads dependency

This static C++ library uses CMake's built-in FindThreads and privately
links Threads::Threads. On native Linux/glibc 2.34+, CMake may prove that
libc already provides pthread symbols. The converter verifies the actual
executable probe and matching direct PRIVATE link with no inherited
compile/link options. No additional link flag is invented. The SDKSubdir variant
resolves Threads in the root CMakeLists.txt and privately links it from the
sole static target in one direct child directory.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/72-native-private-threads/SDK \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$work/staged"
cp -R examples/72-native-private-threads/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

Both consumers call a C-compatible function implemented in the C++
library that launches a thread, joins it, and returns 42.
See the generated [Package.swift](SDK/Package.swift).
The child-directory variant is also verified:

```sh
subdir_work="$(mktemp -d)"
./build/cmake2spm examples/72-native-private-threads/SDKSubdir \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$subdir_work/staged"
cp -R examples/72-native-private-threads/Consumer "$subdir_work/"
swift run --package-path "$subdir_work/Consumer" CppConsumer
swift run --package-path "$subdir_work/Consumer" SwiftConsumer
```

See its actual [Package.swift](SDKSubdir/Package.swift).
Requires native Linux/glibc 2.34+, CMake 4.5+ and Swift.

```sh
python3 tests/verify-examples.py --case native-private-threads --case native-private-threads-subdir --check-snapshots
```

The SDKNativeLinks variant additionally links the native Linux libraries
`rt` and `pthread`. They are verified as direct native toolchain links and
remain explicit Linux-only linker settings; only the independently proven
empty Threads::Threads import is omitted. The runtime worker verifies the
realtime clock and its native thread identity.

```sh
links_work="$(mktemp -d)"
./build/cmake2spm examples/72-native-private-threads/SDKNativeLinks \
  -DCMAKE_BUILD_TYPE=SwiftPM --stage-dir "$links_work/staged"
cp -R examples/72-native-private-threads/Consumer "$links_work/"
swift run --package-path "$links_work/Consumer" CppConsumer
swift run --package-path "$links_work/Consumer" SwiftConsumer
python3 tests/verify-examples.py --case native-private-threads-links --check-snapshots
```

See the generated [Package.swift](SDKNativeLinks/Package.swift).

The checked-in manifest is also directly buildable with SwiftPM without a
CMake configure step. On native Linux, run `swift build --package-path examples/72-native-private-threads/SDK` (or replace `SDK` with
`SDKSubdir` or `SDKNativeLinks`).
