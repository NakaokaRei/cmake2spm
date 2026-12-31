# Split installed headers with packaging metadata

The [split-directory example](../62-split-installed-directories/README.md)
is extended with CMake package configuration files, an exported static
library target, a pkg-config file, CPack configuration and a source man
page. The converter accounts for the evaluated root installation rules and
configure outputs without copying this build-only metadata into the
Swift package. Public and private generated headers retain their separate
roles.

```sh
work="$(mktemp -d)"
./build/cmake2spm examples/63-split-installed-package-metadata/SDK --stage-dir "$work/staged"
cp -R examples/63-split-installed-package-metadata/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers verify the result 42 and public constant 40.
See the generated [Package.swift](../generated/split-installed-package-metadata/Package.swift).
No installation or packaging command is run during conversion.

```sh
python3 tests/verify-examples.py --case split-installed-package-metadata --check-snapshots
```
