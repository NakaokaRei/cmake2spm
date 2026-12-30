#pragma once

#include "cmake.hpp"

namespace cmake2spm {

// Recognize one unused, empty imported interface target from the native
// CMake FindThreads module. This is not a translation of a Threads link.
bool verify_unused_threads_probe(const Json &configuration, const Json &owner,
    const fs::path &reply, const fs::path &root, const fs::path &build);

} // namespace cmake2spm
