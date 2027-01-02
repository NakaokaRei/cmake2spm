# Examples

Build cmake2spm once from the repository root (CMake 4.2+):

```sh
cmake -S . -B build
cmake --build build
```

Each example README explains its CMake targets, prerequisites, conversion
commands, generated manifest, and how to run the independent consumer.

| Example | What it demonstrates | Generated output | CI runtime |
| --- | --- | --- | --- |
| [01-c-adder](01-c-adder/README.md) | One C library with a public header | [Package.swift](01-c-adder/CAdder/Package.swift) | Linux / macOS |
| [02-modular-cpp](02-modular-cpp/README.md) | C++17 library with a private source dependency | [Package.swift](02-modular-cpp/Package.swift) | Linux / macOS |
| [03-mixed-sdk](03-mixed-sdk/README.md) | Source and XCFramework dependencies, pre-generated headers, and a PRIVATE C++ header-only dependency | [C](03-mixed-sdk/variants/mixed-sdk/Package.swift), [C++17](03-mixed-sdk/variants/mixed-sdk-private-cpp/Package.swift) | macOS |
| [04-runtime-data](04-runtime-data/README.md) | C library with resources | [Package.swift](04-runtime-data/Package.swift), [Resources.swift](04-runtime-data/Resources.swift) | Linux / macOS |
| [05-multi-product](05-multi-product/README.md) | Multiple products sharing a PUBLIC dependency; automatic discovery can expose a PRIVATE dependency as a separate product | [Selected](05-multi-product/variants/multi-product-selected/Package.swift), [Automatic](05-multi-product/variants/multi-product-automatic/Package.swift) | Linux / macOS |
| [06-multi-product-cpp](06-multi-product-cpp/README.md) | A PRIVATE C++ implementation exported as a separate product (C++17 and C++20) | [C++17](06-multi-product-cpp/variants/multi-product-cpp17/Package.swift), [C++20](06-multi-product-cpp/variants/multi-product-cpp20/Package.swift), [C++17 native math](06-multi-product-cpp/variants/multi-product-cpp-math17/Package.swift), [Nested C++20](06-multi-product-cpp/variants/multi-product-cpp-nested20/Package.swift) | Linux / macOS; math Linux only |
| [07-public-source-sdk](07-public-source-sdk/README.md) | Automatically stage transitive PUBLIC source dependencies | [Package.swift](07-public-source-sdk/Output/Package.swift) | Linux / macOS |
| [08-private-source-sdk](08-private-source-sdk/README.md) | Automatic scope for PRIVATE-only source dependencies, SDK-only and independent products | [Automatic](08-private-source-sdk/variants/private-source-sdk-auto/Package.swift), [SDK only](08-private-source-sdk/variants/private-source-sdk-single/Package.swift) | Linux / macOS |
| [09-multiple-fetchcontent](09-multiple-fetchcontent/README.md) | Independent products share a verified PRIVATE FetchContent source dependency | [Package.swift](09-multiple-fetchcontent/Package.swift) | Linux / macOS |
| [10-multiple-fetchcontent-cpp](10-multiple-fetchcontent-cpp/README.md) | Independent C++20 products share a PRIVATE pugixml source dependency | [Package.swift](10-multiple-fetchcontent-cpp/Package.swift) | Linux / macOS |
| [11-automatic-fetchcontent](11-automatic-fetchcontent/README.md) | Normal CMake dependency resolution with automatic pinned source staging | [Package.swift](11-automatic-fetchcontent/Package.swift) | Linux / macOS |
| [12-configured-fetchcontent](12-configured-fetchcontent/README.md) | Automatically discover two pinned C/C++ dependencies with project configuration | [Package.swift](12-configured-fetchcontent/Package.swift) | Linux / macOS |
| [13-fetchcontent-source-subdir](13-fetchcontent-source-subdir/README.md) | Pinned xxHash with a nested CMake source entry point | [Package.swift](13-fetchcontent-source-subdir/Package.swift) | Linux / macOS |
| [14-nested-fetchcontent-source-subdir](14-nested-fetchcontent-source-subdir/README.md) | Local fetched target with corresponding nested CMake source/build directories | [Package.swift](14-nested-fetchcontent-source-subdir/Package.swift) | Linux / macOS |
| [15-fetched-system-includes](15-fetched-system-includes/README.md) | Explicit conversion of PRIVATE fetched SYSTEM include roots from real GoogleTest | [Package.swift](15-fetched-system-includes/Package.swift) | Linux / macOS |
| [17-public-source-fetchcontent](17-public-source-fetchcontent/README.md) | Two local C products with a PUBLIC link and an internal PRIVATE cJSON dependency | [Package.swift](17-public-source-fetchcontent/Package.swift) | Linux / macOS |
| [18-public-fetchcontent-diamond](18-public-fetchcontent-diamond/README.md) | Multi-level PUBLIC C dependencies share a PRIVATE fetched implementation | [Package.swift](18-public-fetchcontent-diamond/Package.swift) | Linux / macOS |
| [19-public-fetchcontent-cpp](19-public-fetchcontent-cpp/README.md) | C++17/C++20 PUBLIC dependency diamond with a PRIVATE pugixml source dependency | [C++17](19-public-fetchcontent-cpp/variants/public-fetchcontent-cpp17/Package.swift), [C++20](19-public-fetchcontent-cpp/variants/public-fetchcontent-cpp20/Package.swift) | Linux / macOS |
| [20-mixed-public-fetchcontent-cpp](20-mixed-public-fetchcontent-cpp/README.md) | C++20 PUBLIC products with direct PRIVATE pugixml links at multiple graph depths | [Package.swift](20-mixed-public-fetchcontent-cpp/Package.swift) | Linux / macOS |
| [21-multiple-targets-fetchcontent](21-multiple-targets-fetchcontent/README.md) | One local fetched source with two linked internal static targets | [Package.swift](21-multiple-targets-fetchcontent/Package.swift) | Linux / macOS |
| [22-multiple-targets-gmock](22-multiple-targets-gmock/README.md) | One real pinned archive builds GoogleMock and GoogleTest as internal targets | [Package.swift](22-multiple-targets-gmock/Package.swift) | Linux / macOS |
| [23-normal-pinned-git](23-normal-pinned-git/README.md) | Automatic acquisition of a commit-pinned Git dependency with two local products | [Package.swift](23-normal-pinned-git/Package.swift) | Linux / macOS |
| [24-normal-git-source-subdir](24-normal-git-source-subdir/README.md) | Commit-pinned xxHash Git checkout with a nested CMake source entry | [Package.swift](24-normal-git-source-subdir/Package.swift) | Linux / macOS |
| [25-native-zlib](25-native-zlib/README.md) | Resolve a directly linked native zlib import automatically | [Package.swift](25-native-zlib/SDK/Package.swift) | Linux / macOS |
| [26-libspng](26-libspng/README.md) | Unmodified real libspng v0.7.4 with native zlib and math links | [Package.swift](26-libspng/Package.swift) | Linux / macOS |
| [27-multiple-inferred-archives](27-multiple-inferred-archives/README.md) | Infer two native static archive artifacts directly from a CMake target | [Linux Package.swift](27-multiple-inferred-archives/variants/multiple-inferred-linux-archives/Package.swift), [generated module maps](27-multiple-inferred-archives/variants/multiple-inferred-linux-generated-maps/Package.swift) | Linux / macOS and iOS SDK integration tests |
| [28-find-library-native-archive](28-find-library-native-archive/README.md) | Infer a find_library-resolved STATIC or UNKNOWN imported C archive from its public include tree | [STATIC Linux Package.swift](28-find-library-native-archive/variants/find-library-native-archive/Package.swift), [UNKNOWN Linux Package.swift](28-find-library-native-archive/variants/find-library-unknown-archive/Package.swift), [configured UNKNOWN Package.swift](28-find-library-native-archive/variants/find-library-configured-archive/Package.swift), [module map](28-find-library-native-archive/variants/find-library-native-archive/SwiftPMBinaryArtifacts/number.artifactbundle/include/module.modulemap) | Linux / macOS integration test |
| [29-independent-binary-products](29-independent-binary-products/README.md) | Independent C products sharing a private imported archive, with another private archive and a standalone product | [Linux Package.swift](29-independent-binary-products/Package.swift) | Linux, macOS and iOS single/paired SDK integration tests |
| [30-implicit-cxx-standard](30-implicit-cxx-standard/README.md) | Preserve CMake's implicit compiler C++ standard and GNU/ISO dialect | [GNU/Linux Package.swift](30-implicit-cxx-standard/SDK/Package.swift) | Ubuntu / GCC default mode |
| [31-native-implicit-link-libraries](31-native-implicit-link-libraries/README.md) | Preserve verified native GNU/Linux implicit libm for C++ source libraries | [Linux Package.swift](31-native-implicit-link-libraries/SDK/Package.swift) | Linux |
| [32-libpng](32-libpng/README.md) | Unmodified libpng with configure-generated headers or the explicit real AWK header utility graph | [Fallback Linux Package.swift](32-libpng/variants/libpng-configured-header-utility/Package.swift), [AWK Linux Package.swift](32-libpng/variants/libpng-build-header-utility/Package.swift) | x86_64 Linux snapshots; macOS native OSS tests |
| [33-configured-header-build-include](33-configured-header-build-include/README.md) | Configure-generated header with only its original build include directory | [Package.swift](33-configured-header-build-include/Package.swift) | Linux / macOS |
| [34-libogg](34-libogg/README.md) | Infer a configure-generated public header and merge source/build public includes | [Package.swift](34-libogg/Package.swift) | Linux / macOS |
| [35-configured-multi-product](35-configured-multi-product/README.md) | Default discovery of independent products with configure-generated public headers | [Package.swift](35-configured-multi-product/Package.swift) | Linux / macOS |
| [36-build-header-utility](36-build-header-utility/README.md) | Explicitly opt into a named utility and infer one generated C header | [Package.swift](36-build-header-utility/Package.swift), [header](36-build-header-utility/generated/version.h) | Linux / macOS |
| [36-private-configured-graph](36-private-configured-graph/README.md) | Default inference of private configure-generated headers in a nested PRIVATE static graph | [Package.swift](36-private-configured-graph/Package.swift), [Leaf module map](36-private-configured-graph/SwiftPMHeaders/Leaf/module.modulemap), [Middle module map](36-private-configured-graph/SwiftPMHeaders/Middle/module.modulemap) | Linux / macOS |
| [37-libyaml](37-libyaml/README.md) | Default inference for a sole unlisted root configure_file header | [Package.swift](37-libyaml/Package.swift), [config.h](37-libyaml/config.h) | Linux / macOS |
| [37a-unlisted-configured-header](37a-unlisted-configured-header/README.md) | Default inference of an unlisted C configure_file header | [Package.swift](37a-unlisted-configured-header/Package.swift), [header](37a-unlisted-configured-header/generated/config.h) | Linux / macOS |
| [38-public-configured-graph](38-public-configured-graph/README.md) | Configure-generated PRIVATE headers in a PUBLIC local static graph | [C Package.swift](38-public-configured-graph/variants/public-configured-graph/Package.swift), [C++20 Package.swift](38-public-configured-graph/variants/public-configured-graph-cpp20/Package.swift) | Linux / macOS |
| [38a-public-configured-diamond](38a-public-configured-diamond/README.md) | Share a configured Leaf across two PUBLIC dependency branches | [All products](38a-public-configured-diamond/Package.swift), [Root only](38a-public-configured-diamond/single/Package.swift) | Linux / macOS |
| [39-miniz-amalgamation](39-miniz-amalgamation/README.md) | Real miniz configure-generated C inputs and installed public headers | [Amalgamated manifest](39-miniz-amalgamation/variants/miniz-amalgamation/Package.swift), [Ordinary manifest](39-miniz-amalgamation/variants/miniz-installed-headers/Package.swift) | Linux / GCC snapshot; macOS OSS test |
| [40-cmark-installed-headers](40-cmark-installed-headers/README.md) | Infer installed public source and generated headers from cmark | [Package.swift](40-cmark-installed-headers/Package.swift) | Linux / macOS |
| [41-jansson-installed-headers](41-jansson-installed-headers/README.md) | Infer mirrored public headers and keep private configured headers isolated | [Package.swift](41-jansson-installed-headers/Package.swift) | Linux / macOS |
| [42-cjson-installed-headers](42-cjson-installed-headers/README.md) | Infer installed source-only C public headers | [Package.swift](42-cjson-installed-headers/Package.swift) | Linux / macOS |
| [43-lz4-installed-headers](43-lz4-installed-headers/README.md) | Export the installed public subset and required local header dependencies from a nested CMake library directory | [Package.swift](43-lz4-installed-headers/Package.swift) | Linux / macOS |
| [39a-configured-c-source](39a-configured-c-source/README.md) | Automatically infer configure-generated C source and public header | [Package.swift](39a-configured-c-source/Package.swift), [C source](39a-configured-c-source/generated/sdk.c) | Linux / macOS |
| [44-cjson-installed-graph](44-cjson-installed-graph/README.md) | Separate installed source header owners and public dependencies in one CMake directory | [Both products](44-cjson-installed-graph/Package.swift), [Utils](44-cjson-installed-graph/utils/Package.swift), [Base](44-cjson-installed-graph/base/Package.swift) | Linux / macOS |
| [45-tinyxml2-installed-headers](45-tinyxml2-installed-headers/README.md) | Infer C++ installed headers when the CMake public include is the package root | [C++17](45-tinyxml2-installed-headers/variants/tinyxml2-installed-cpp17/Package.swift), [C++20](45-tinyxml2-installed-headers/variants/tinyxml2-installed-cpp20/Package.swift) | Linux / macOS |
| [46-double-conversion-installed](46-double-conversion-installed/README.md) | Preserve installed C++ header namespace and normalize a hyphenated target | [Named](46-double-conversion-installed/Package.swift), [Automatic Linux](46-double-conversion-installed/auto-linux/Package.swift) | Linux / macOS |
| [47-libcbor-installed-directory](47-libcbor-installed-directory/README.md) | Infer header-only installed directory and configure-generated public headers | [Package.swift](47-libcbor-installed-directory/Package.swift) | Linux / macOS |
| [48-utf8proc-included-data](48-utf8proc-included-data/README.md) | Preserve an included C data file without compiling it separately | [Package.swift](48-utf8proc-included-data/Package.swift) | Linux / macOS |
| [49-json-c-traced-private-header](49-json-c-traced-private-header/README.md) | Infer installed and unlisted configure-generated private C headers | [Package.swift](49-json-c-traced-private-header/Package.swift) | Linux / macOS |
| [50-public-header-fileset](50-public-header-fileset/README.md) | Preserve a namespaced PUBLIC file set with generated C++ headers | [Package.swift](50-public-header-fileset/Package.swift) | Linux / macOS |
| [51-materialx-core-fileset](51-materialx-core-fileset/README.md) | Real MaterialXCore public file set with source and configure-generated headers | [Package.swift](51-materialx-core-fileset/Package.swift) | Linux snapshot |
| [52-multiple-header-filesets](52-multiple-header-filesets/README.md) | Combine multiple PUBLIC source/generated HEADERS sets with a PRIVATE source set | [Package.swift](52-multiple-header-filesets/Package.swift) | Linux / macOS |
| [53-automatic-localization-exclusion](53-automatic-localization-exclusion/README.md) | Keep unreferenced CMake localization while excluding it from SwiftPM scanning | [Package.swift](53-automatic-localization-exclusion/SDK/Package.swift) | Linux / macOS |
| [54-configured-cpp-source](54-configured-cpp-source/README.md) | Infer configure-generated C++20 source and public header | [Package.swift](54-configured-cpp-source/Package.swift) | Linux / macOS |
| [55-split-installed-headers](55-split-installed-headers/README.md) | Infer separate installed source and configured public headers | [Package.swift](55-split-installed-headers/Package.swift) | Linux / macOS |
| [56-overlapping-header-file-sets](56-overlapping-header-file-sets/README.md) | Preserve a header in both PUBLIC and PRIVATE HEADERS sets without exposing the private API | [Package.swift](56-overlapping-header-file-sets/Package.swift) | Linux / macOS |
| [56a-local-compiler-flags](56a-local-compiler-flags/README.md) | Explicitly preserve compiler flags for a local package | [Package.swift](56a-local-compiler-flags/SDK/Package.swift) | Linux / macOS |
| [57-expat-installed-local-flags](57-expat-installed-local-flags/README.md) | Infer Expat public/configured headers with explicit local compiler flags | [Package.swift](57-expat-installed-local-flags/Package.swift) | Linux |
| [58-libjpeg-turbo-configured-headers](58-libjpeg-turbo-configured-headers/README.md) | Infer libjpeg-turbo public and private configure outputs | [Package.swift](58-libjpeg-turbo-configured-headers/Package.swift) | Linux |
| [59-public-header-prelude](59-public-header-prelude/README.md) | Emit a C standard-header prelude for direct Swift import | [Package.swift](59-public-header-prelude/Package.swift) | Linux |
| [60-libdeflate-diagnostics](60-libdeflate-diagnostics/README.md) | Convert a pinned static C library with opt-in diagnostic flags | [Package.swift](60-libdeflate-diagnostics/Package.swift) | Linux |
| [61-cares-diagnostics](61-cares-diagnostics/README.md) | Explicit configured public/private headers and diagnostic flags | [Package.swift](61-cares-diagnostics/Package.swift) | Linux |
| [62-split-installed-directories](62-split-installed-directories/README.md) | Separate public header installation and nested C implementation | [Package.swift](62-split-installed-directories/Package.swift) | macOS/Linux |
| [63-split-installed-package-metadata](63-split-installed-package-metadata/README.md) | CMake export, package configuration and man pages | [Package.swift](63-split-installed-package-metadata/Package.swift) | macOS/Linux |
| [64-configured-source-list](64-configured-source-list/README.md) | Configure-written literal CMake source list | [Package.swift](64-configured-source-list/Package.swift) | macOS/Linux |
| [65-unused-threads-probe](65-unused-threads-probe/README.md) | Unused native FindThreads configuration probe | [Package.swift](65-unused-threads-probe/Package.swift) | Linux |
| [66-cares-automatic-headers](66-cares-automatic-headers/README.md) | Automatic c-ares installed header and source-list discovery | [Package.swift](66-cares-automatic-headers/Package.swift) | Linux |
| [67-libxml2-namespaced-headers](67-libxml2-namespaced-headers/README.md) | Explicit libxml2 namespaced configured headers | [Package.swift](67-libxml2-namespaced-headers/Package.swift) | Linux |
| [68-libxml2-automatic-headers](68-libxml2-automatic-headers/README.md) | Automatic libxml2 installed namespace and configured headers | [Package.swift](68-libxml2-automatic-headers/Package.swift) | Linux |
| [69-libuv-linux-links](69-libuv-linux-links/README.md) | Native Linux pthread/rt links and preserved local compiler flags | [Package.swift](69-libuv-linux-links/Package.swift) | Linux |
| [70-libuv-module-header](70-libuv-module-header/README.md) | Automatic single library and Clang module entry with complete public include directory | [Named](70-libuv-module-header/Package.swift), [Automatic](70-libuv-module-header/targetless/Package.swift) | Linux |

| [71-spdlog-native-threads](71-spdlog-native-threads/README.md) | Verified native libc Threads dependency and compiled C++ logging | [Package.swift](71-spdlog-native-threads/Package.swift) | Linux |
| [72-native-private-threads](72-native-private-threads/README.md) | Verified PRIVATE native libc Threads in root or child directory and explicit native links | [Root](72-native-private-threads/SDK/Package.swift), [subdir](72-native-private-threads/SDKSubdir/Package.swift), [native links](72-native-private-threads/SDKNativeLinks/Package.swift) | Linux |
| [73-libxml2-native-threads](73-libxml2-native-threads/README.md) | Automatic installed headers with native PRIVATE Threads and math | [Explicit](73-libxml2-native-threads/Package.swift), [Automatic](73-libxml2-native-threads/automatic/Package.swift) | Linux |
| [74-multiple-native-threads](74-multiple-native-threads/README.md) | Independent PUBLIC/PRIVATE native Threads products | [Package.swift](74-multiple-native-threads/SDK/Package.swift) | Linux |
| [75-native-threads-source-graph](75-native-threads-source-graph/README.md) | Native Threads on a leaf or multi-level source graph | [Leaf](75-native-threads-source-graph/Package.swift), [non-leaf](75-native-threads-source-graph/variants/nonleaf/Package.swift), [deep](75-native-threads-source-graph/variants/deep/Package.swift) | Linux |
| [76-executable-source-chain](76-executable-source-chain/README.md) | C or C++17 executable linking a four-library source chain | [C](76-executable-source-chain/Tool/Package.swift), [C++17](76-executable-source-chain/ToolCpp/Package.swift), [All products](76-executable-source-chain/variants/all/Package.swift) | Linux / macOS |
| [77-executable-xxhash-chain](77-executable-xxhash-chain/README.md) | Six static libraries including pinned xxHash in an executable | [Package.swift](77-executable-xxhash-chain/Output/Package.swift) | Linux / macOS |
| [78-private-interface-source-leaves](78-private-interface-source-leaves/README.md) | Static C++20 leaves and a real xxHash C library forwarded privately | [C++20](78-private-interface-source-leaves/SDK/Package.swift), [xxHash](78-private-interface-source-leaves/OSS/Package.swift) | Linux / macOS |
| [79-private-interface-source-graph](79-private-interface-source-graph/README.md) | Recursive PRIVATE source branches with real xxHash and cJSON | [Package.swift](79-private-interface-source-graph/SDK/Package.swift) | Linux / macOS |
| [80-private-interface-shared-source](80-private-interface-shared-source/README.md) | Shared transitive static dependency across PRIVATE source branches | [Package.swift](80-private-interface-shared-source/SDK/Package.swift) | Linux / macOS |
| [81-nested-private-interface-source](81-nested-private-interface-source/README.md) | Nested PRIVATE INTERFACE wrappers forwarding shared static source dependencies | [Package.swift](81-nested-private-interface-source/SDK/Package.swift) | Linux / macOS |
| [82-private-interface-mapped-binaries](82-private-interface-mapped-binaries/README.md) | Auto or explicit flat/nested PRIVATE INTERFACE reuse of two static XCFrameworks and a source leaf | [Package.swift](82-private-interface-mapped-binaries/SDK/Package.swift) | macOS; Linux manifest |
| [83-public-binary-source-graph](83-public-binary-source-graph/README.md) | Automatic macOS XCFramework reuse through PUBLIC C++ and optional nested PRIVATE forwarding, prebuilt/configured and inferred private headers (including root trace), plus runtime resources | [Package.swift](83-public-binary-source-graph/SDK/Package.swift) | macOS; Linux manifest |
| [84-ios-configured-header-graph](84-ios-configured-header-graph/README.md) | Existing static iOS XCFramework, PUBLIC C++ dependency, private configure-generated header, and runtime resources | [Package.swift](84-ios-configured-header-graph/SDK/Package.swift) | iOS device and Simulator link |
| [85-ios-private-interface-forwarding](85-ios-private-interface-forwarding/README.md) | Flat or nested PRIVATE INTERFACE wrapper tree forwarding a local source library and an existing static iOS XCFramework | [Package.swift](85-ios-private-interface-forwarding/SDK/Package.swift) | iOS device and Simulator link |
| [86-ios-public-private-source-graph](86-ios-public-private-source-graph/README.md) | PUBLIC C++ header closure together with nested PRIVATE INTERFACE static source and binary leaves | [Package.swift](86-ios-public-private-source-graph/SDK/Package.swift) | iOS device and Simulator link |
| [86 resource variant](86-ios-public-private-source-graph/variants/resources/README.md) | Mixed static iOS graph with local and configured runtime data | [Package.swift](86-ios-public-private-source-graph/variants/resources/Package.swift) | iOS device and Simulator link |
| [86 configured-header variant](86-ios-public-private-source-graph/variants/configured-header/README.md) | Private configure-generated header in a forwarded source leaf with runtime resources | [Package.swift](86-ios-public-private-source-graph/variants/configured-header/Package.swift) | iOS device and Simulator link |
| [87-cxx-inferred-archive](87-cxx-inferred-archive/README.md) | Automatically package pinned pugixml C++ static archives and generate module maps from a file set or a [find_library include directory](87-cxx-inferred-archive/variants/find-library/README.md); [mixed existing XCFramework](87-cxx-inferred-archive/variants/mixed-existing/README.md) | [macOS](87-cxx-inferred-archive/variants/macos/Package.swift), [iOS](87-cxx-inferred-archive/variants/ios/Package.swift) | macOS execution, iOS device and Simulator link |
| [87 mixed existing XCFramework](87-cxx-inferred-archive/variants/mixed-existing/README.md) | Raw pugixml archive and existing xxHash XCFramework in a single source target | [macOS](87-cxx-inferred-archive/variants/mixed-existing/macos/Package.swift), [iOS](87-cxx-inferred-archive/variants/mixed-existing/ios/Package.swift) | macOS execution, iOS device and Simulator link |
| [88-default-native-apple-archives](88-default-native-apple-archives/README.md) | Bare staged invocation infers a native macOS static archive and exports two independent C++ products | [Package.swift](88-default-native-apple-archives/variants/macos/Package.swift) | macOS execution |
| [89-unused-native-zlib-import](89-unused-native-zlib-import/README.md) | Unused FindZLIB import does not require replay or link flags | [Package.swift](89-unused-native-zlib-import/SDK/Package.swift) | Linux / macOS |
| [90-native-linux-raw-zlib](90-native-linux-raw-zlib/README.md) | Prove an absolute native libz.so link without a map | [Package.swift](90-native-linux-raw-zlib/SDK/Package.swift) | Linux |

## Differential examples

| Example | What it demonstrates | Generated output | CI runtime |
| --- | --- | --- | --- |
| [91-static-archive-extraction-caveat](91-static-archive-extraction-caveat/README.md) | Known source/static archive extraction difference and native binary mitigation; not source equivalence | [C++](91-static-archive-extraction-caveat/Registry/Package.swift), [C](91-static-archive-extraction-caveat/Hooks/Package.swift) | x86_64 Linux |

The differential example uses a separate verification script; it is not included
in the successful-conversion example index.

Generated manifests live with their examples, not in a shared output directory.
The self-contained examples marked as directly buildable in their READMEs
include a `Package.swift` beside `CMakeLists.txt`. Other examples contain
the actual generated manifest and any recorded auxiliary files alongside
their README, or under local `variants/` for multiple configurations. Those
snapshots represent the staged package: follow the README to acquire
dependencies and generate the full buildable package. CI compares the
actual generated bytes and runs consumers in Debug and Release.

Run all supported examples and check the snapshots:

```sh
python3 tests/verify-examples.py --check-snapshots --output "$(mktemp -d)/examples"
```

Use `--case` to select specific examples (see their READMEs) or omit
`--output` for a temporary directory. Use `--workers 2 --build-jobs 2` to verify
independent examples concurrently while bounding each case's CMake and SwiftPM
build jobs. The default is serial; snapshot checks and artifact aggregation are
performed after successful case verification. To refresh snapshots after a converter
change, run `python3 tests/verify-examples.py --update-snapshots`. Review the
changes before committing. Mixed SDK runtime requires macOS.

Exact output and toolchain versions are also archived by the
[SwiftPM compatibility workflow](https://github.com/NakaokaRei/cmake2spm/actions/workflows/swiftpm.yml)
as `example-manifests-ubuntu-24.04-attempt-N` and
`example-manifests-macos-26-attempt-N`, where N is the workflow run attempt.
The artifact records the commit and toolchain versions. A verified example
artifact may be retained even if a separate compatibility suite fails; it
does not certify the entire workflow. The runner copies the verified files
automatically, and artifacts expire after 30 days.
