# C++ products with a privately linked implementation

The `SDK` is a C++20 version of the [multi-product C example](../05-multi-product/README.md).
Two PUBLIC products share a C++ surface. Their Shared library links the
Hidden implementation PRIVATELY; selecting the Hidden product separately
exposes its C++ API without compiling the implementation twice.

On macOS or Linux with CMake 4.5+ and Swift with C++ interop support, first
build the converter from the repository root.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/06-multi-product-cpp/SDK \
  --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
for consumer in PublicConsumer HiddenConsumer CombinedConsumer; do
  cp -R "examples/06-multi-product-cpp/$consumer" "$work/"
  swift run --package-path "$work/$consumer" SwiftConsumer
  swift run --package-path "$work/$consumer" CppConsumer
done
```

The public consumer cannot import the separately selectable Hidden facade;
the other clients can import and call its C++ methods. All consumers exit
successfully: RootA and RootB produce 42 and 43 for the same input, and the
Hidden method returns 2. The Swift targets opt in to `.interoperabilityMode(.Cxx)`.

To generate the same graph using ISO C++17, add `-DCMAKE_CXX_STANDARD=17`;
use a new stage directory. The converter preserves the CMake dialect and
the generated facade contains a C++ translation unit. Integration tests
verify both dialects.

Inspect the actual [C++17 manifest](../generated/multi-product-cpp17/Package.swift) and
[C++20 manifest](../generated/multi-product-cpp20/Package.swift), including the generated
[C++ facade module map](../generated/multi-product-cpp20/SwiftPMPrivateProducts/Hidden/include/module.modulemap)
and [shim.cpp](../generated/multi-product-cpp20/SwiftPMPrivateProducts/Hidden/shim.cpp).

Run both configurations with independent Swift/C++ clients and check snapshots:

```sh
python3 tests/verify-examples.py --case multi-product-cpp17 --case multi-product-cpp20 \
  --check-snapshots --output "$(mktemp -d)/example"
```

## Native Linux math library

On Linux, enable the optional `HiddenMath.cpp` implementation. CMake links
`m` privately, and the generated manifest retains `.linkedLibrary("m")`
on `Hidden_cmake2spm_impl` only. It does not link `m` again on the public
facade. The math function is executed by the public and combined consumers.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/06-multi-product-cpp/SDK \
  --stage-dir "$work/staged" \
  -DCMAKE_CXX_STANDARD=17 -DEXAMPLE_CPP_NATIVE_MATH=ON
cat "$work/staged/Package.swift"
python3 tests/verify-examples.py --case multi-product-cpp-math17 \
  --check-snapshots --output "$work/verified"
```

See the actual [Linux C++17 math manifest](../generated/multi-product-cpp-math17/Package.swift).
The independent Swift and C++ consumers produce the same results as the
original example, in Debug and Release. This option is deliberately limited
to Linux; it does not imply arbitrary system-library mapping.

## Nested PRIVATE source dependencies

The optional nested configuration adds a static `Detail` library used only by
`Hidden`. The CMake graph is:

```text
RootA ──PUBLIC──┐
                Shared ──PRIVATE── Hidden ──PRIVATE── Detail
RootB ──PUBLIC──┘
```

Automatic discovery exports all five products, while the original Hidden
and Detail implementations are each compiled once. Selecting only a root
or Hidden does not expose Detail's private header; Detail can be selected
as its own product.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/06-multi-product-cpp/SDK \
  --stage-dir "$work/staged" \
  -DEXAMPLE_CPP_NESTED_PRIVATE=ON -DCMAKE_CXX_STANDARD=20
cat "$work/staged/Package.swift"
for consumer in PublicConsumer HiddenConsumer CombinedConsumer DetailConsumer NestedConsumer; do
  cp -R "examples/06-multi-product-cpp/$consumer" "$work/"
  swift run --package-path "$work/$consumer" SwiftConsumer
  swift run --package-path "$work/$consumer" CppConsumer
done
python3 tests/verify-examples.py --case multi-product-cpp-nested20 \
  --check-snapshots --output "$work/verified"
```

Inspect the generated [nested C++20 manifest](../generated/multi-product-cpp-nested20/Package.swift)
and the [Detail module map](../generated/multi-product-cpp-nested20/SwiftPMPrivateProducts/Detail/include/module.modulemap).
The nested consumers exit successfully with RootA = 42, RootB = 43,
Hidden = 2 and Detail = 2. CI verifies both build configurations on macOS
and Linux without the original include directories or CMake.

The converter infers public header staging from the evaluated PUBLIC links.
Adding `--export-dependency-headers` explicitly produces the same staged files.

For these staged projects, the converter infers the target layout and public
header staging from the evaluated PUBLIC and PRIVATE links. Adding
`--narrow-target-path --export-dependency-headers` explicitly produces the same
staged files. CI checks both this default and the explicit layouts.
