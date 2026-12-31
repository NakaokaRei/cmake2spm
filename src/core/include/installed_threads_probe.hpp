#pragma once

#include "cmake.hpp"

namespace cmake2spm {

// Recognize one unused, empty imported interface target from the native
// CMake FindThreads module. This is not a translation of a Threads link.
bool verify_unused_threads_probe(const Json &configuration, const Json &owner,
    const fs::path &reply, const fs::path &root, const fs::path &build);

// Verify one direct PUBLIC or PRIVATE link to an empty native FindThreads target
// proven to require no additional linker or compiler options.
bool verify_native_libc_threads_link(const Json &configuration, const Json &owner,
    const Json &entry, const Json &imported, const Json &link,
    const fs::path &root, const fs::path &build);

// Read-only projection for source-header layout analysis. Only an already
// proven semantically empty native Threads edge is removed from the copy;
// target graph conversion independently verifies the original File API.
Json native_threads_source_layout_view(const Json &configuration, const Json &owner,
    const fs::path &reply, const fs::path &root, const fs::path &build);

} // namespace cmake2spm
