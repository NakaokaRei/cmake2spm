#pragma once

#include "cmake.hpp"

namespace cmake2spm {

struct SplitInstallMetadata {
    std::set<fs::path> configured_files;
    bool export_seen = false;
};

// Account for selected-target export metadata and direct installed
// package-config outputs, plus source-only manual pages. No files are
// copied or installed by this proof.
bool collect_split_install_metadata(SplitInstallMetadata &metadata, const Json &installer,
    const Json &entry, const fs::path &relative, const fs::path &root, const fs::path &build);

} // namespace cmake2spm
