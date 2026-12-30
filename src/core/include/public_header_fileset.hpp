#pragma once

#include "installed_headers.hpp"

namespace cmake2spm {

// Derive the exact public headers from a standalone static target's evaluated
// PUBLIC HEADERS file sets. Source-only PRIVATE header sets remain private;
// configure-time build bases are mirrored without introducing unrelated roots.
std::optional<InstalledHeaderPlan> infer_public_header_fileset(
    const Json &target, const fs::path &root, const fs::path &build_root);

// A whole-directory automatic fallback must never expose private HEADERS
// members from a mixed-visibility file set whose exact layout was not proven.
bool private_fileset_overlaps_public_root(const Json &target, const fs::path &cmake_root,
                                          const fs::path &public_root);

} // namespace cmake2spm
