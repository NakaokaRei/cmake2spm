#pragma once

#include "cmake.hpp"
#include <map>

namespace cmake2spm {

bool may_trace_root_configured_headers(const fs::path &source);
std::set<fs::path> configured_utility_trace_outputs(const Json &target,
    const fs::path &cmake_root, const fs::path &build_root,
    const std::set<std::string> &declared_utilities);
Strings infer_configured_headers(const Json &target, const fs::path &root,
                                 const fs::path &cmake_root, const fs::path &build_root,
                                 bool proven_source_graph = false,
                                 bool use_root_configure_trace = false,
                                 const fs::path &apple_graph_trace = {});
// Build-private includes in a scoped source graph must match the owner's
// exact staged proof, never an exported or another target's header directory.
std::map<fs::path, fs::path> read_private_configured_includes(const Json &target,
    const fs::path &root, const fs::path &build_root, const std::set<fs::path> &approved);
fs::path read_public_include(const Json &target, const fs::path &root, const fs::path &build_root,
                             const std::set<fs::path> *approved_build_headers = nullptr);

} // namespace cmake2spm
