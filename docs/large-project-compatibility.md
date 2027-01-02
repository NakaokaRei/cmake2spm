# Large-project compatibility probes

[Documentation index](README.md) · [Verified compatibility tests](testing.md)

These experiments supplement the small regression fixtures. The aim is to
convert real, unmodified, multi-module C++ projects, first with the minimum
staged invocation:

```sh
cmake2spm PROJECT --stage-dir OUTPUT
```

A successful configure or target list is **not** a successful conversion.
The target is source compilation and an independent consumer using SwiftPM
in Debug and Release, without CMake. Record destination-specific evidence;
do not generalize a selected module to an entire upstream project.

## Initial Linux x86_64 probes

CMake 4.5.2, Ninja, GNU 14.2.0; source archives pinned to upstream tags.
These rows are diagnostics, not claims of SwiftPM compatibility.

| Upstream project | Minimum command | Focused investigation |
| --- | --- | --- |
| [OpenCV 4.12.0](https://github.com/opencv/opencv/tree/4.12.0) | CMake configure succeeds. The unused-import and verified native raw zlib fixes move conversion past those errors. It now reaches `IlmImf`'s configure-generated `IlmBaseConfig.h` | Static core/imgproc target enumeration succeeds. Selected `opencv_core` has 24 C++ compile groups and reaches unverified `pthread` linkage. Disabling CPU dispatch still leaves four groups with source-specific definitions. The selected `IlmImf` preview now reaches the same generated-header diagnostic. Supplying both generated configuration headers and the explicit IlmImf headers moves to unmapped compiler flags, including architecture/visibility/threading options. No OpenCV manifest/build yet. |
| [Protobuf 31.1](https://github.com/protocolbuffers/protobuf/tree/v31.1) | Configure succeeds; `fake_plugin` has a non-link build dependency on `protoc` | With tests and protoc binaries disabled, 97 static targets enumerated; selected `libprotobuf` rejects its imported zlib dependency. With explicit `--auto-headers --system-zlib`, it reaches an unsupported Abseil INTERFACE target (`absl_check`). A runtime-only profile, with zlib disabled as a diagnostic contrast, reaches the same Abseil target even with a pinned local Abseil source snapshot. No manifest/build yet. |
| [gRPC 1.83.1](https://github.com/grpc/grpc/tree/v1.83.1) | Stage copying rejects a test symlink | After preparing 13 pinned upstream submodule archives and excluding unused symlink-containing paths, CMake configure and target listing succeed: 205 targets, 127 static libraries. Selected `grpc++` rejects its target name, while selected `grpc` rejects `Threads::Threads`. No manifest/build yet. |
| [ITK 5.4.4](https://github.com/InsightSoftwareConsortium/ITK/tree/v5.4.4) | Configure from the converter repository hits a VNL relative tests-directory check; from a neutral working directory configure succeeds and `H5detect` fails a non-link build dependency | Static PNG-focused configure and target listing succeed: 113 targets, 58 static libraries. Selected `ITKIOPNG` rejects imported header-only `ITKInternalEigen3::Eigen`. No manifest/build yet. |

### Reproduction

Download and extract the official source archives (SHA-256 of downloaded
codeload archive, not a signature or hash supplied by upstream):

| Source archive | SHA-256 |
| --- | --- |
| [OpenCV 4.12.0](https://codeload.github.com/opencv/opencv/tar.gz/refs/tags/4.12.0) | `44c106d5bb47efec04e531fd93008b3fcd1d27138985c5baf4eafac0e1ec9e9d` |
| [Protobuf v31.1](https://codeload.github.com/protocolbuffers/protobuf/tar.gz/refs/tags/v31.1) | `c3a0a9ece8932e31c3b736e2db18b1c42e7070cd9b881388b26d01aa71e24ca2` |
| [gRPC v1.83.1](https://codeload.github.com/grpc/grpc/tar.gz/refs/tags/v1.83.1) | `60caa8397426d8a500e3e57ab6a49d1cb5aa62a36f2591eb9da3d77fa38ad8c9` |
| [ITK v5.4.4](https://codeload.github.com/InsightSoftwareConsortium/ITK/tar.gz/refs/tags/v5.4.4) | `683027617442391220eb79869d71652a54c4b47517ca6ca14d4b01c2583f5a1c` |
| [Abseil 20250127.0](https://codeload.github.com/abseil/abseil-cpp/tar.gz/refs/tags/20250127.0) (Protobuf source dependency) | `16242f394245627e508ec6bb296b433c90f8d914f73b9c026fddb905e27276e8` |

Use a fresh output path for each attempt. The focused OpenCV configuration
is still an ordinary CMake build, not a rewritten CMakeLists.txt:

```sh
export CMAKE_GENERATOR=Ninja
cmake2spm ./opencv-4.12.0 --list-targets \
  -DBUILD_LIST=core,imgproc -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF \
  -DBUILD_opencv_apps=OFF -DWITH_IPP=OFF -DWITH_OPENCL=OFF \
  -DWITH_ITT=OFF -DWITH_ADE=OFF -DWITH_FFMPEG=OFF
cmake2spm ./opencv-4.12.0 opencv_core --print-manifest \
  -DBUILD_LIST=core,imgproc -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF \
  -DBUILD_opencv_apps=OFF -DWITH_IPP=OFF -DWITH_OPENCL=OFF \
  -DWITH_ITT=OFF -DWITH_ADE=OFF -DWITH_FFMPEG=OFF
cmake2spm ./protobuf-31.1 --list-targets \
  -Dprotobuf_BUILD_TESTS=OFF -Dprotobuf_BUILD_PROTOC_BINARIES=OFF \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF
cmake2spm ./protobuf-31.1 libprotobuf --stage-dir protobuf-spm \
  -Dprotobuf_BUILD_TESTS=OFF -Dprotobuf_BUILD_PROTOC_BINARIES=OFF \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF
cmake2spm ./protobuf-31.1 libprotobuf --auto-headers --system-zlib \
  --stage-dir protobuf-with-zlib-spm -Dprotobuf_BUILD_TESTS=OFF \
  -Dprotobuf_BUILD_PROTOC_BINARIES=OFF -Dprotobuf_BUILD_SHARED_LIBS=OFF
cmake2spm ./grpc-1.83.1 grpc++ --stage-dir grpc-spm \
  --stage-exclude test --stage-exclude examples \
  --stage-exclude spm-core-include --stage-exclude spm-cpp-include \
  --stage-exclude Package.swift -DgRPC_BUILD_TESTS=OFF -DgRPC_BUILD_CODEGEN=OFF
```

The last command diagnoses the source tarball without submodules. For the
subsequent test, populate the 13 submodule paths and exact commits listed in the
[probe lock](large-project-probes/grpc-1.83.1-submodules.json) inside a fresh
copy of the tag archive, using upstream codeload archives of those commits.
The lock records the observed archive checksums. Alternatively, use the
upstream [recursive checkout instructions](https://github.com/grpc/grpc/blob/master/BUILDING.md).
The commands below were exercised against the pinned archive preparation;
additional paths might need exclusion in a more complete recursive checkout.

```sh
cmake2spm ./grpc-with-pinned-submodules --list-targets \
  --stage-exclude test --stage-exclude examples \
  --stage-exclude spm-core-include --stage-exclude spm-cpp-include \
  --stage-exclude Package.swift \
  --stage-exclude third_party/protoc-gen-validate/example-workspace \
  -DgRPC_BUILD_TESTS=OFF -DgRPC_BUILD_CODEGEN=OFF
cmake2spm ./grpc-with-pinned-submodules grpc++ --stage-dir grpc-complete-spm \
  --stage-exclude test --stage-exclude examples \
  --stage-exclude spm-core-include --stage-exclude spm-cpp-include \
  --stage-exclude Package.swift \
  --stage-exclude third_party/protoc-gen-validate/example-workspace \
  -DgRPC_BUILD_TESTS=OFF -DgRPC_BUILD_CODEGEN=OFF
```

Using `grpc` instead of `grpc++` in the second command (with a fresh output
directory) reaches the Threads import diagnostic. The upstream Swift package
is an independent comparison, not a generated result of cmake2spm.

### Runtime-only Protobuf contrast

These settings isolate the runtime from protoc, libprotoc and upb generators.
The ordinary zlib-enabled attempt hits the imported zlib dependency; the
zlib-disabled diagnostic reaches the Abseil dependency. Disabling zlib is
not represented as a conversion fix.

```sh
cmake2spm ./protobuf-31.1 libprotobuf --stage-dir protobuf-runtime \
  -Dprotobuf_BUILD_TESTS=OFF -Dprotobuf_BUILD_PROTOC_BINARIES=OFF \
  -Dprotobuf_BUILD_LIBPROTOC=OFF -Dprotobuf_BUILD_LIBUPB=OFF \
  -Dprotobuf_BUILD_EXAMPLES=OFF -Dprotobuf_BUILD_CONFORMANCE=OFF \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF
```

Repeat with a new output directory and `-Dprotobuf_WITH_ZLIB=OFF`. A further
diagnostic uses the pinned Abseil archive above extracted into
`vendor/absl` of a disposable Protobuf copy and passes
`--fetchcontent-source absl=vendor/absl` with the zlib-disabled profile; it
reaches the same `absl_check` error. A future runtime acceptance test
round-trips an upstream checked-in generated type such as `Any`; test a
matched-release host protoc separately.

### ITK PNG-focused probe

```sh
cmake2spm ./ITK-5.4.4 --list-targets \
  -DITK_BUILD_DEFAULT_MODULES=OFF -DModule_ITKIOPNG=ON \
  -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF
cmake2spm ./ITK-5.4.4 ITKIOPNG --stage-dir itk-png-spm \
  -DITK_BUILD_DEFAULT_MODULES=OFF -DModule_ITKIOPNG=ON \
  -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF
```

The default configure result changes with the caller's working directory:
running from the cmake2spm source root hits VNL's relative `EXISTS "tests"`
check and attempts to add a missing VNL tests directory. A bare invocation
from a neutral directory without that relative `tests` directory configures,
then reaches the H5detect dependency diagnostic. This is a project configure
issue, not evidence of a successful default conversion.

The focused module depends on ITKIOImageBase and ITKPNG. Its eventual runtime
test should round-trip a synthetic 2×2 image through explicit PNG ImageIO,
then separately use automatic format selection to check factory registration.
No runtime check has yet passed.

## Additional candidates

These are planned probes, not supported projects.

| Project | Initial scope | Distinct build patterns |
| --- | --- | --- |
| [VTK](https://github.com/Kitware/VTK) | CommonCore and a dependent module | CMake module declarations, generated headers and visualization libraries |
| [Open3D](https://github.com/isl-org/Open3D) | CPU C++ core | Third-party source and prebuilt dependencies, optional platform features |
| [GDAL](https://github.com/OSGeo/gdal) | Core and one raster driver | Driver plugins, external libraries, runtime resources |
| [LLVM/Clang](https://github.com/llvm/llvm-project) | Support and one dependent library | Host tools, TableGen, generated files, platform-specific flags |
| [Qt 6](https://github.com/qt/qtbase) | Qt Core | Generated sources, moc/rcc, resources, toolchain and platform modules |

Apply fixes to generic CMake patterns and add focused, reproducible regression
examples with actual generated output as the support expands.
