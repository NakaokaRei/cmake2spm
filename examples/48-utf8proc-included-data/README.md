# utf8proc: installed root header and included C data source

[utf8proc v2.12.0](https://github.com/JuliaStrings/utf8proc/tree/v2.12.0)
lists only `utf8proc.c` as a compiled C source. That file includes
`utf8proc_data.c`, a table of Unicode data, as source text. The converter
exports the explicitly installed `utf8proc.h` from the root CMake include
directory, preserves the data file, and does not compile it separately.

Requires CMake 4.5+, Swift 6.2+, and a native C compiler. From the repository root:

```sh
work="$(mktemp -d)"
curl -fsSL https://codeload.github.com/JuliaStrings/utf8proc/tar.gz/refs/tags/v2.12.0 -o "$work/utf8proc.tar.gz"
echo "f564011d38b2888d583d510b08e69ffa15aa117155db1b9b49ef1dfe1fa25111  $work/utf8proc.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/utf8proc.tar.gz" -C "$work"
./build/cmake2spm "$work/utf8proc-2.12.0" --stage-dir "$work/staged" \
  -DBUILD_SHARED_LIBS=OFF -DUTF8PROC_ENABLE_TESTING=OFF -DUTF8PROC_INSTALL=ON --omit-flag=-fPIC
cat "$work/staged/Package.swift"
cp -R examples/48-utf8proc-included-data/Consumer "$work/"
swift run --package-path "$work/Consumer" CConsumer
swift run --package-path "$work/Consumer" SwiftConsumer
```

The [generated manifest](../generated/utf8proc-included-data/Package.swift)
contains exactly one compiled source. Both consumers normalize decomposed
UTF-8 to its NFC representation.

```sh
python3 tests/verify-examples.py --case utf8proc-included-data --check-snapshots
```
