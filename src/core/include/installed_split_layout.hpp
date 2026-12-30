#pragma once

#include "installed_headers.hpp"

namespace cmake2spm {

// Prove ownership of a separate installed public-header directory and a
// nested static C library, with direct configure-generated root headers.
std::optional<InstalledHeaderPlan> infer_split_installed_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &build_root,
    bool native_zlib_probe);

} // namespace cmake2spm
