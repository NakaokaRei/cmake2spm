# Multiple C++ products sharing a fetched dependency

Alpha and Beta are C++20 static libraries with independent public headers.
Both privately link one pinned pugixml v1.15 source library. The example's
CMake project explicitly links the native math library to pugixml on Unix.
C++ compiler drivers normally supply that library implicitly, but a Swift
consumer's linker needs the dependency to be declared.

```text
Alpha ── PRIVATE ──┐
                   ├── pugixml-static (FetchContent)
Beta  ── PRIVATE ──┘
```

Build cmake2spm as described in the [examples index](../README.md). On macOS
or Linux with CMake 4.5+, Swift 6 and C++20 support, run from the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/10-multiple-fetchcontent-cpp/SDK \
  --auto-fetchcontent --stage-dir "$work/staged" \
  -DCMAKE_BUILD_TYPE=SwiftPM -DCMAKE_CXX_SCAN_FOR_MODULES=OFF --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/10-multiple-fetchcontent-cpp/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
```

The CMake option disables C++ module scanning because these sources use
ordinary headers, not C++20 module imports. CMake 4.5 can add an internal
standard library module target when scanning is enabled; cmake2spm does
not convert C++ language modules. Do not disable scanning for projects
that require them. The example explicitly omits the CMake PIC flag.

The [generated Package.swift](../generated/multiple-fetchcontent-cpp20/Package.swift)
contains two products, C++20, and one internal pugixml compilation target
with no public pugixml headers. Both consumers return success after
checking 42 and 43. To rerun the verification:

```sh
python3 tests/verify-examples.py --case multiple-fetchcontent-cpp20 --check-snapshots
```
