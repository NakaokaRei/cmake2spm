# libuv: native Linux system library links

[libuv 1.51.0](https://github.com/libuv/libuv/tree/v1.51.0) selects native
Linux sources and explicitly links pthread, dl, rt and m in CMake.
The converter now verifies and retains direct native pthread and rt links.
The example chooses the public headers needed on Linux and preserves
the evaluated visibility and strict-aliasing flags. SwiftPM represents
those flags as unsafeFlags and therefore this is a **local path
dependency**, not a versioned SwiftPM dependency.

```sh
work="$(mktemp -d)"
git clone --depth 1 --branch v1.51.0 https://github.com/libuv/libuv.git "$work/upstream"
test "$(git -C "$work/upstream" rev-parse HEAD)" = 5152db2cbfeb5582e9c27c5ea1dba2cd9e10759b
./build/cmake2spm "$work/upstream" uv_a --stage-dir "$work/staged" \
  -DLIBUV_BUILD_SHARED=OFF -DLIBUV_BUILD_TESTS=OFF -DLIBUV_BUILD_BENCH=OFF \
  -DCMAKE_BUILD_TYPE=SwiftPM --omit-standard-flags \
  --preserve-compiler-flag=-fno-strict-aliasing --preserve-compiler-flag=-fvisibility=hidden \
  --export-header include/uv.h=uv.h --export-header include/uv/errno.h=uv/errno.h \
  --export-header include/uv/version.h=uv/version.h --export-header include/uv/unix.h=uv/unix.h \
  --export-header include/uv/linux.h=uv/linux.h --export-header include/uv/threadpool.h=uv/threadpool.h
cp -R examples/69-libuv-linux-links/Consumer "$work/"
swift run --package-path "$work/Consumer" SwiftConsumer
swift run --package-path "$work/Consumer" CConsumer
```

Both consumers initialize an independent event loop, fire a timer once,
close its handle and cleanly close the loop. See the generated Linux
[Package.swift](../generated/libuv-linux-links/Package.swift).
No network request is performed; the staged configuration targets Linux.

```sh
python3 tests/verify-examples.py --case libuv-linux-links --check-snapshots
```
