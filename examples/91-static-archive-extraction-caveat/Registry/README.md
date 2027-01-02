# Registry: unreferenced C++ static initializer

The archive contains `api.cpp` and `registration.cpp`. The independent
consumer references the API, not the registration translation unit. Ordinary
native archive extraction returns 42; SwiftPM source consumption returns 73
on the tested Linux toolchain because the registration initializer runs.
Native CMake with `-DWHOLE=ON` also returns 73 deliberately.

[Reproduction commands and the native binary mitigation](../README.md)
use independent C++ and Swift consumers in Debug and Release.
The [Package.swift](Package.swift) is the actual converter output, not a
hand-written approximation.
