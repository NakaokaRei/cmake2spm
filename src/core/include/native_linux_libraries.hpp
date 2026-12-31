#pragma once

#include "cmake.hpp"

namespace cmake2spm {

// Verify a direct native Linux system link in the same evaluated configure.
// Only the explicit pthread and rt library names are supported here; this
// is not a translation of compiler flags such as -pthread.
bool verified_linux_system_link(const Json &target, const Json &link, const fs::path &build);

} // namespace cmake2spm
