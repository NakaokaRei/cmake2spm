# Static archive extraction: a source-conversion caveat

A CMake static archive can leave an unneeded archive member out of the final
link. When SwiftPM builds a library from source, its build system may combine
or directly link objects, so both programs can link successfully but behave
differently. Merely setting the library product's type to `.static` does not
guarantee equivalent archive-member extraction.

These are deliberately **differential examples**, not supported-equivalence
examples. They were verified on native x86_64 GNU/Linux with Swift 6.4.3 and
Clang 21, in Debug and Release. No Apple-platform behavior is asserted.

| CMake input | Actual generated manifest | Native CMake | SwiftPM source | Packed native archive |
| --- | --- | --- | --- | --- |
| [Registry](Registry/CMakeLists.txt): unused C++ static initializer | [Package.swift](Registry/Package.swift) | 42 | 73 | 42 |
| [Hooks](Hooks/CMakeLists.txt): unused strong definition of weak C hook | [Package.swift](Hooks/Package.swift) | 42 | 73 | 42 |

Registry also has the `WHOLE` CMake option, which deliberately links the whole
archive; its native consumer returns 73. Hooks demonstrates that the difference
is not limited to C++ static initialization.

## Reproduce

From the repository root, build the converter and run this dedicated Linux test:

```sh
cmake -S . -B build
cmake --build build
python3 tests/verify-static-archive-extraction.py
```

The test configures and builds the independent CMake consumers, regenerates
each committed manifest in a clean temporary source copy, and checks its bytes.
It then runs independent C/C++ and Swift consumers against the generated source
package in Debug and Release. Finally it packages the original native archive
using the existing Linux artifact bundle command and repeats both consumers.
CMake is unavailable on the consumer PATH in each SwiftPM run. The test
asserts the documented observed divergence and the native-binary mitigation;
if a future SwiftPM toolchain changes this behavior, reassess the documented
limitation rather than treating source equivalence as established.

For an individual manual example, use a disposable copy so the generated
manifest committed beside CMakeLists.txt remains intact:

```sh
work=$(mktemp -d)
cp -R examples/91-static-archive-extraction-caveat/Registry "$work/source"
rm "$work/source/Package.swift"
cmake -S "$work/source" -B "$work/native" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/native"
"$work/native/probe"
build/cmake2spm "$work/source" registry --stage-dir "$work/converted"
cmp "$work/converted/Package.swift" examples/91-static-archive-extraction-caveat/Registry/Package.swift
```

For Hooks, substitute the directory and target name `hooks`. The
[consumer templates](Consumers/) show the separate source and binary package
manifests used by the test. The binary path packages a native archive with
its original member granularity and validates the bytes; it does not silently
convert source code to a binary. The test does not require a network download.

These snapshots are checked by the dedicated differential test rather than
the normal successful-conversion example index. See
[static library linking semantics](../../docs/conversion.md#static-library-linking-semantics).
