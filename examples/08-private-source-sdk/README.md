# Private source libraries

An ordinary CMake graph of three static libraries connected exclusively by
PRIVATE links. Only SDK's own API is visible to a consumer selecting SDK.

```text
SDK ── PRIVATE ── Transform ── PRIVATE ── Detail
```

On macOS or Linux, build cmake2spm using CMake 4.5 or newer as described in
the [examples index](../README.md). From the repository root:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/08-private-source-sdk/SDK --stage-dir "$work/staged"
cat "$work/staged/Package.swift"
for consumer in Consumer CombinedConsumer; do
  cp -R "examples/08-private-source-sdk/$consumer" "$work/"
  swift run --package-path "$work/$consumer" SwiftConsumer
  swift run --package-path "$work/$consumer" CConsumer
done
```

Automatic discovery produces SDK, Transform and Detail as separate products.
Transform and Detail have a separate public target and one implementation
target. The SDK-only consumer cannot use the private APIs, but the combined
consumer selects the other products explicitly. Each source is compiled once.
Both consumers check that the answer is 42.

To generate a package with just the SDK product, explicitly select SDK, and
run only the first consumer:

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/08-private-source-sdk/SDK SDK --stage-dir "$work/staged"
cp -R examples/08-private-source-sdk/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
```

Generated manifests: [automatic](../generated/private-source-sdk-auto/Package.swift)
and [SDK only](../generated/private-source-sdk-single/Package.swift).
CI runs independent Swift and C consumers and rejects private API access:

```sh
python3 tests/verify-examples.py --case private-source-sdk-auto --case private-source-sdk-single --check-snapshots
```
