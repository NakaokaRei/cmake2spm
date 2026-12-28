# Normal dependency resolution with a pinned Git repository

Alpha and Beta are independently selectable static C products sharing
a PRIVATE cJSON implementation. CMake fetches the real cJSON repository
at the full commit `c859b25da02955fef659d658b8f324b5cde87be3`,
with no submodules or shallow/custom Git options.

```text
Alpha ── PRIVATE ── cJSON ── one pinned Git checkout
Beta  ── PRIVATE ─────┘
```

Build cmake2spm with CMake 4.5 or newer and Git available, as described
in the [examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/23-normal-pinned-git/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/23-normal-pinned-git/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The conversion verifies the ordinary CMake checkout and independently
observed pin, requires the exact clean origin and commit, compares the
source bytes and evaluated graph after offline staging, and drops the Git
repository metadata. The [generated manifest](../generated/normal-pinned-git/Package.swift)
contains two public products and one private cJSON target. No acquisition
flag, dependency name, or mapping file is required. Both consumers check
42 and 43 without importing cJSON's private API, running CMake or cloning
the Git repository. Noncommit references, implicit submodules, shallow
or custom acquisition, and modified checkouts are rejected.

```sh
python3 tests/verify-examples.py --case normal-pinned-git --check-snapshots
```
