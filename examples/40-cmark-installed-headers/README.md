# Infer an installed public header group from cmark

Unmodified [cmark 0.31.1](https://github.com/commonmark/cmark/tree/0.31.1)
has an ordinary static library and a separate executable. Its evaluated
CMake installation metadata identifies the library archive and a file
installer for cmark.h plus its two configure-generated public headers.
The converter uses the exact public source/build include roots and header
installer, instead of exporting the whole source directory. It does not
run CMake install, build the executable, or execute a generator utility.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/commonmark/cmark/tar.gz/refs/tags/0.31.1 -o "$work/cmark.tar.gz"
echo "3da93db5469c30588cfeb283d9d62edfc6ded9eb0edc10a4f5bbfb7d722ea802  $work/cmark.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/cmark.tar.gz" -C "$work"
./build/cmake2spm "$work/cmark-0.31.1" cmark --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 --omit-flag=-fPIC \
  --omit-flag=-fvisibility=hidden --omit-standard-flags
cat "$work/staged/Package.swift"
cp -R examples/40-cmark-installed-headers/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated manifest](../generated/cmark-installed-headers/Package.swift)
retains the C99 library and its compile definition. Both consumers check
that a parsed Markdown heading has level 2. The three exported headers and
the generated inputs are byte-identical to explicit staging.

```sh
python3 tests/verify-examples.py --case cmark-installed-headers --check-snapshots
```
