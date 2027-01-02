# Infer a C++ archive from find_library and an include directory

Use the [pugixml example](../../README.md) with
`-DPUGI_FIND_LIBRARY=ON`. CMake resolves the local static archive through
`find_library()`, creates a named `UNKNOWN IMPORTED` target and supplies
its ordinary interface include directory. It does not declare a HEADERS
file set or a module map. cmake2spm proves the archive path from expanded
CMake configuration, then infers the complete C++ header tree.

```cmake
find_library(PUGI_ARCHIVE NAMES pugixml
    PATHS "${PUGI_ROOT}/lib/${PUGI_SDK}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH REQUIRED)
add_library(Vendor::pugixml UNKNOWN IMPORTED)
set_target_properties(Vendor::pugixml PROPERTIES
    IMPORTED_LOCATION "${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Vendor::pugixml INTERFACE "${PUGI_ROOT}/include")
target_link_libraries(PugiArchive PRIVATE Vendor::pugixml)
```

For a fresh copy of the prepared input from the parent example:

```sh
cmake2spm "$work/input" PugiArchive --headers include --auto-xcframework \
  --stage-dir "$work/find-library-macos" -DPUGI_FIND_LIBRARY=ON \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE=
cmake2spm "$work/input" PugiArchive --headers include --auto-xcframework \
  --ios-device-and-simulator --stage-dir "$work/find-library-ios" \
  -DPUGI_FIND_LIBRARY=ON -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE=
```

The generated package and XCFramework contents must match the
parent file-set variant (Info.plist values compared structurally).
CI checks that identity and builds the independent C++ and Swift clients
using the find_library-produced package in Debug and Release.
The include directory must contain only regular headers and directories
with an optional root module map; mixed C/C++ compilation, extra source
files, symlinks and ambiguous include roots are rejected.
No mapping JSON is needed.
