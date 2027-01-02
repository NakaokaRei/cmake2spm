# Hooks: weak default and unreferenced strong override

The archive contains `api.c` with a weak default hook and `override.c` with a
strong hook. The consumer references only `value()`. Ordinary native archive
extraction returns 42; SwiftPM source consumption returns 73 on the tested
Linux toolchain. No C++ static initializer is involved.

[Reproduction commands and the native binary mitigation](../README.md)
use independent C and Swift consumers in Debug and Release.
The [Package.swift](Package.swift) is the actual converter output, not a
hand-written approximation.
