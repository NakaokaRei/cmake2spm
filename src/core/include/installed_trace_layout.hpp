#pragma once

#include "installed_headers.hpp"

namespace cmake2spm {

// A sole root C target may search its configured directory for a private
// header that is not a target source. Require exact configure trace outputs,
// installed public headers, and fully accounted-for build input files.
std::optional<InstalledHeaderPlan> infer_traced_root_install_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const Json &headers, const fs::path &reply, const fs::path &root,
    const fs::path &build_root, const std::set<fs::path> &install_metadata);

} // namespace cmake2spm
