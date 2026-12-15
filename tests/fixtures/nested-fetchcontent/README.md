# Nested FetchContent fixture

`mid-src` is a minimal CMake library that fetches a pinned cJSON release. The
checked-in archive is byte-pinned by the end-to-end test and contains only
these two source files. Recreate it from this directory on Linux with:

```sh
tar --format=ustar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner -cf - mid-src | gzip -n > mid.tar.gz
```

`twin-src` is a second wrapper that requests the exact same cJSON archive. Use
the command above with `twin-src` and `twin.tar.gz` substituted to recreate it.
The shared-dependency test calls through both wrappers and expects one cJSON
target. Brotli's common target is a fourth independent archive in that test.
