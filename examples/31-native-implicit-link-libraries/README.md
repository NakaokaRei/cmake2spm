# Preserve native C++ compiler link libraries

A CMake static C++ library calls `std::fmod` while publishing a C-compatible
interface. CMake's GNU C++ link driver supplies the native math library
implicitly, so there is no `target_link_libraries(MathSDK PRIVATE m)`
declaration. SwiftPM may instead link a Swift or C executable against the
compiled C++ target; the C++ compiler's implicit native library is not
necessarily supplied by that executable's link driver.

Use the experimental `--preserve-native-link-libraries` option to infer it
from the evaluated CMake File API toolchain. The initial supported
translation is the standard GNU/Linux math library, producing
`.linkedLibrary("m", .when(platforms: [.linux]))` on the C++ source target.
The converter verifies the native architecture and the compiler's native
library search order instead of forwarding arbitrary implicit link flags
or replacing custom math installations. On Apple hosts no Linux math
setting is added.

```sh
work="$(mktemp -d)"
cp -R examples/31-native-implicit-link-libraries/SDK "$work/input"
./build/cmake2spm "$work/input" --preserve-native-link-libraries --stage-exclude Package.swift --stage-dir "$work/staged"
cp -R examples/31-native-implicit-link-libraries/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The actual [Linux Package.swift](SDK/Package.swift)
is committed for review. The fixture's CMake source needs no explicit
link-library mapping. The runner also checks that an already declared
math library is not duplicated, and that the conversion cannot replace an
alternate toolchain or sysroot.

```sh
python3 tests/verify-examples.py --case native-implicit-link-libraries --check-snapshots
```

## Build the checked-in package

```sh
swift build --package-path examples/31-native-implicit-link-libraries/SDK
```
