#pragma once

#include "cmake.hpp"

namespace cmake2spm {

// Verify a direct native Linux system link in the same evaluated configure.
// Only the explicit pthread, rt and m library names are supported here; this
// is not a translation of compiler flags such as -pthread.
bool verified_linux_system_link(const Json &target, const Json &link, const fs::path &build);

// A literal native libz.so path is safe only when it identifies the same
// shared object selected by the evaluated ordinary Linux compiler.
bool verified_linux_raw_zlib_link(const Json &target, const Json &link, const fs::path &build);

// Prove that the selected native CMake driver actually linked the built-in
// FindThreads libc-pthread executable without a separate thread library.
bool verified_linux_libc_threads_probe(const fs::path &build, const fs::path &builtin,
                                       const std::string &language);

} // namespace cmake2spm
