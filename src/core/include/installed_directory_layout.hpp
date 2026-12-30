#pragma once

#include "installed_headers.hpp"

namespace cmake2spm {

// Narrow install(DIRECTORY ... FILES_MATCHING PATTERN "*.h") layout for a
// sole local static C library with source and two configured include roots.
std::optional<InstalledHeaderPlan> infer_installed_directory_layout(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &build_root);

} // namespace cmake2spm
