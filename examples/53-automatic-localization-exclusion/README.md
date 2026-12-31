# Automatically exclude unrelated localization from SwiftPM scanning

A standalone C library has a root SwiftPM target path and a CMake-only vendor
directory containing an unrelated `.lproj` folder with a strings file.
SwiftPM may try to process that localization even though it is not an input
to the selected CMake library. Ordinary automatic discovery keeps the
directory and file in the staged package, but adds a target exclusion
after checking the evaluated source and install inputs. An explicit resource,
overlapping include, or opaque installer is not automatically excluded.

Requires CMake 4.5+, Swift 6.2+, and a C compiler.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/53-automatic-localization-exclusion/SDK --stage-exclude Package.swift --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/53-automatic-localization-exclusion/Consumer "$work/"
swift run --package-path "$work/Consumer" Consumer
```

The consumer checks 42. The localization remains byte-for-byte in the staged
tree and the original CMake input is unchanged. See the
[generated Package.swift](SDK/Package.swift).
Explicit `--headers` conversion retains its manual `--target-exclude` control.

```sh
python3 tests/verify-examples.py --case automatic-localization-exclusion --check-snapshots
```

## Build the checked-in package

```sh
swift build --package-path examples/53-automatic-localization-exclusion/SDK
```
