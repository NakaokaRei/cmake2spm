#pragma once

#include "cmake.hpp"

#include <map>
#include <set>
#include <string>

namespace cmake2spm {

struct TargetSelection {
    std::map<std::string, Json> entries, abstract_entries;
    std::string selected_id, package_name;
    std::map<std::string, std::string> available_products;
    std::set<std::string> selected_products;
};

struct ConfiguredHeaderPlan {
    Strings generated;
    std::map<std::string, std::set<fs::path>> by_target;
};

// Strict read-only default preflight. Do not change existing conversion mode
// when any selected independent static source root cannot be proven.
std::optional<ConfiguredHeaderPlan> infer_default_configured_headers(const Options &options,
    const Json &configuration, const fs::path &reply, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root);

// Select the requested project-owned roots from one evaluated CMake configuration.
TargetSelection select_targets(const Options &options, const Json &configuration,
                               const fs::path &reply, const fs::path &cmake_root,
                               const fs::path &build_root);

} // namespace cmake2spm
