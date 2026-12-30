#pragma once

#include "cmake.hpp"

namespace cmake2spm {

struct InstalledHeaderPlan {
    Strings generated;
    Strings exported;
};

// Infer a local static library's explicit installed header group from its
// evaluated CMake directory and target, without executing cmake --install.
std::optional<InstalledHeaderPlan> infer_installed_source_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &cmake_root,
    const fs::path &build_root, bool native_zlib_probe = false);

} // namespace cmake2spm
