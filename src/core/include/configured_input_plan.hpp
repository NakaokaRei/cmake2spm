#pragma once

#include "conversion.hpp"

#include <map>
#include <set>

namespace cmake2spm {

// Resolve explicitly requested or proven configure-time inputs before staging.
// Only a proven standalone layout may switch the selected conversion mode.
struct ConfiguredInputPlan {
    std::map<std::string, std::set<fs::path>> by_target;
    bool public_graph = false;
    std::string package_name;
    fs::path export_directory;
};

ConfiguredInputPlan plan_configured_inputs(Options &options, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root, const fs::path &auxiliary,
    bool eligible_default, bool trace_default_headers, bool eligible_apple_graph = false);

} // namespace cmake2spm
