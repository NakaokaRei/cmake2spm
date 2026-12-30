# Configure-generated C++ source

This standalone C++20 static library uses CMake `configure_file` to
produce its complete source and public header in one build include
directory. The converter automatically stages the evaluated generated
inputs, exports the public header, and retains C++20. It does not execute
a custom build rule. CMake module scanning is disabled because this example
uses ordinary headers, not named C++ modules.

Requires CMake 4.5+, Swift 6.2+, and a C++20 compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/54-configured-cpp-source/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/54-configured-cpp-source/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

Both consumers verify 42. See the actual
[Package.swift](../generated/configured-cpp-source/Package.swift),
[generated source](../generated/configured-cpp-source/generated/value.cpp)
and [public header](../generated/configured-cpp-source/SwiftPMHeaders/ConfiguredCpp/value.hpp).

The equivalent explicit conversion is:

```sh
./build/cmake2spm examples/54-configured-cpp-source/SDK ConfiguredCpp \
  --generated-source generated/value.cpp --generated-header generated/value.hpp \
  --export-header generated/value.hpp --stage-dir "$work/explicit"
```

```sh
python3 tests/verify-examples.py --case configured-cpp-source --check-snapshots
```
