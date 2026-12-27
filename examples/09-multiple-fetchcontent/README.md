# Multiple products sharing a fetched dependency

Two independent project-owned C static libraries, Alpha and Beta, privately
link a single pinned cJSON source dependency through CMake FetchContent.

```text
Alpha ── PRIVATE ──┐
                   ├── cJSON (FetchContent)
Beta  ── PRIVATE ──┘
```

On macOS or Linux, build cmake2spm using CMake 4.5 or newer as described in
the [examples index](../README.md). Internet access is needed at conversion
time to acquire the pinned SHA256-verified archive. The SwiftPM build uses
only the staged files.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/09-multiple-fetchcontent/SDK \
  --auto-fetchcontent --stage-dir "$work/staged" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-flag=-fvisibility=hidden
cat "$work/staged/Package.swift"
cp -R examples/09-multiple-fetchcontent/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The project disables cJSON's optional tests and compiler diagnostics.
The conversion supplies the policy minimum required by cJSON's legacy
CMake file and explicitly omits the visibility flag. Both consumers select
Alpha and Beta and verify 42 and 43. cJSON is one internal compilation target,
not its own SwiftPM product. The [generated manifest](../generated/multiple-fetchcontent/Package.swift)
is committed and CI compares the regenerated output, builds independent
Swift and C consumers in Debug and Release, and rejects access to cJSON's
private API.

```sh
python3 tests/verify-examples.py --case multiple-fetchcontent --check-snapshots
```

You can also name Alpha or Beta explicitly. The converter verifies exact
PRIVATE links; cross-links among project-owned products and PUBLIC fetched
headers are not supported in this mode.


If the pinned cJSON sources from the conversion above are already available,
reuse them without another download. From the repository root:

```sh
cp -R examples/09-multiple-fetchcontent/SDK "$work/offline-input"
mkdir -p "$work/offline-input/SwiftPMFetchContent"
cp -R "$work/staged/SwiftPMFetchContent/json_vendor" \
  "$work/offline-input/SwiftPMFetchContent/"
./build/cmake2spm "$work/offline-input" \
  --fetchcontent-source json_vendor=SwiftPMFetchContent/json_vendor \
  --stage-dir "$work/offline" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-flag=-fvisibility=hidden
cmp "$work/staged/Package.swift" "$work/offline/Package.swift"
```

The offline-input path is relative to the project for each
`--fetchcontent-source NAME=DIR` argument. This mode trusts the supplied
local checkout; use the acquired pinned sources above for the same inputs.
