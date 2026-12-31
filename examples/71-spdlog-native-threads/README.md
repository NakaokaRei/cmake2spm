# spdlog: native FindThreads dependency

[spdlog 1.15.3](https://github.com/gabime/spdlog/tree/v1.15.3) uses the
CMake built-in `find_package(Threads REQUIRED)` and a PUBLIC
`Threads::Threads` link. On native Linux with glibc 2.34 or newer,
the built-in probe may demonstrate that libc already implements pthreads.
The converter verifies the actual executable probe and empty evaluated
usage requirements; it does not invent a dependency or omit an actual flag.

This example requires native Linux/glibc 2.34+, Git, CMake 4.5+ and Swift.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.15.3 https://github.com/gabime/spdlog.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 6fa36017cfd5731d617e1a934f0e5ea9c4445b13
./build/cmake2spm "$work/upstream" --stage-dir "$work/staged" \
  -DSPDLOG_BUILD_TESTS=OFF -DSPDLOG_BUILD_EXAMPLE=OFF -DSPDLOG_BUILD_BENCH=OFF \
  -DSPDLOG_BUILD_SHARED=OFF -DSPDLOG_FMT_EXTERNAL=OFF -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_CXX_EXTENSIONS=OFF -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags
cp -R examples/71-spdlog-native-threads/Consumer "$work/"
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

See the [actual Package.swift](Package.swift).
The C++ facade explicitly supplies spdlog's upstream PUBLIC
`SPDLOG_COMPILED_LIB` definition, because SwiftPM target settings do not
propagate CMake PUBLIC definitions to consumers. The facade refuses
header-only mode and logs from a real std::thread using the compiled C++
library. Both the independent C++ and Swift executables call the C facade
and succeed only when the expected log was captured. No CMake is used
during consumer builds.

```sh
python3 tests/verify-examples.py --case spdlog-native-threads --check-snapshots
```
