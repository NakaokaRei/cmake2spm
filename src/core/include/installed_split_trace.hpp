#pragma once

#include "installed_split_metadata.hpp"

#include <map>

namespace cmake2spm {

struct ConfiguredSplitInputs {
    std::map<fs::path, fs::path> headers;
    std::set<fs::path> metadata;
};

// Verify the bounded configure trace, independently of target/installation
// ownership, and account for the exact generated inputs and metadata.
std::optional<ConfiguredSplitInputs> verify_split_configure_outputs(
    const fs::path &root, const fs::path &build,
    const std::map<fs::path, std::size_t> &directories, const fs::path &public_dir,
    const fs::path &target_dir, const std::optional<fs::path> &hook,
    const SplitInstallMetadata &metadata, const std::set<fs::path> &sources,
    bool unused_threads, const std::string &target_name);

} // namespace cmake2spm
