# MaterialXCore PUBLIC HEADERS file set

The unmodified [MaterialX v1.39.6](https://github.com/AcademySoftwareFoundation/MaterialX/tree/670d0928feb760bdc7c52f86690aa0837afe35cd)
CMake project uses a shared CMake function to define static C++ targets.
`MaterialXCore` declares a PUBLIC HEADERS file set, containing 18
source headers and a configure-generated `Generated.h`. Both source
and build include roots are in the file set. Select only MaterialXCore;
other MaterialX modules are not part of this example.

This example uses Linux (the evaluated library links `dl`), CMake 4.5+,
Swift 6.2+, and a C++17 compiler. The upstream archive is approximately
110 MB. The checked-in [Linux Package.swift](../generated/materialx-core-fileset/Package.swift)
is the actual converter output, not a manually rewritten manifest.

```sh
work="$(mktemp -d)"
commit=670d0928feb760bdc7c52f86690aa0837afe35cd
curl -fsSL "https://codeload.github.com/AcademySoftwareFoundation/MaterialX/tar.gz/$commit" -o "$work/materialx.tar.gz"
echo "a67f483e0e68beed190ccef3fb0416a74ef7041f74e1c38960d1c19bd25ce2c9  $work/materialx.tar.gz" | sha256sum -c -
tar -xzf "$work/materialx.tar.gz" -C "$work"
./build/cmake2spm "$work/MaterialX-$commit" MaterialXCore --stage-dir "$work/staged" \
  -DMATERIALX_BUILD_GEN_GLSL=OFF -DMATERIALX_BUILD_GEN_OSL=OFF \
  -DMATERIALX_BUILD_GEN_MDL=OFF -DMATERIALX_BUILD_GEN_MSL=OFF \
  -DMATERIALX_BUILD_GEN_SLANG=OFF -DMATERIALX_BUILD_RENDER=OFF \
  -DMATERIALX_BUILD_USE_CCACHE=OFF -DMATERIALX_BUILD_TESTS=OFF \
  -DCMAKE_CXX_EXTENSIONS=OFF -DCMAKE_BUILD_TYPE=SwiftPM \
  --omit-standard-flags --omit-flag=-fvisibility=hidden --omit-flag=-fPIC \
  --omit-flag=-Wunused-parameter --omit-flag=-Wno-missing-braces
cp -R examples/51-materialx-core-fileset/Consumer "$work/"
swift run --package-path "$work/Consumer" -c debug CppConsumer
swift run --package-path "$work/Consumer" -c release CppConsumer
```

The C++ consumer creates a MaterialX document and node, then checks a
typed float input and the version. The converter stages only the declared
public headers in the public header directory; the original checkout
remains unmodified.

```sh
python3 tests/verify-examples.py --case materialx-core-fileset --check-snapshots
```
