# Automatically infer configure-generated headers for independent products

The CMake project defines three independent static libraries, `Left`, `Right`
and `Plain`. During configuration CMake creates a different public header for
`Left` and `Right`; `Plain` uses only ordinary source headers. Each generated
header is declared as an input of its owner, and each owner has separate source
and build public include paths. No build utility is executed.

Requires CMake 4.5+, Swift 6.2+, a C compiler. From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/35-configured-multi-product/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
cp -R examples/35-configured-multi-product/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

The [generated manifest](../generated/configured-multi-product/Package.swift)
contains three independent products and separately scoped public include roots.
Both consumers check the values 17, 23 and 2. The output C package contains the
mirrored headers, not the original build paths. Unproven generated files and
cross-product build includes are not inferred. Explicitly selecting `Left Right
Plain` produces the same package; selecting only one generates just that product.

```sh
python3 tests/verify-examples.py --case configured-multi-product --check-snapshots
```
