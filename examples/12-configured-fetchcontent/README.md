# Automatically discover two configured C/C++ dependencies

Two independent static-library products use separate pinned HTTPS
FetchContent dependencies: JSONSDK is C and XMLSDK is C++17.

```text
JSONSDK ── PRIVATE ── cJSON
XMLSDK  ── PRIVATE ── pugixml
```

Build cmake2spm using CMake 4.5 or newer as described in the
[examples index](../README.md). From the repository root on macOS or Linux:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/12-configured-fetchcontent/SDK --stage-dir "$work/staged" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-flag=-fvisibility=hidden --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/12-configured-fetchcontent/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CppConsumer
swift run --package-path "$work/Consumer" SwiftXMLConsumer
swift run --package-path "$work/Consumer" CppXMLConsumer
```

The project uses cJSON's legacy CMake policy and deliberately omits two
compiler flags for SwiftPM conversion. These are explicit project/conversion
choices, not inferred by the converter. The CMake options are passed to the
normal, observed and offline configurations alike. No dependency names,
mapping file or FetchContent acquisition flag is needed. The verified
staged package includes both source trees and builds without CMake.

The [generated manifest](../generated/configured-fetchcontent/Package.swift)
contains two public products and two internal source-library targets.
The CMake wrapper explicitly declares pugixml's Unix math dependency so
that XMLSDK can link independently through the Swift compiler driver.
The combined consumers verify 42 and 43 without importing the private
libraries. The XML-only consumers also verify 43 without linking JSONSDK.

```sh
python3 tests/verify-examples.py --case configured-fetchcontent --check-snapshots
```
