#pragma once

#include "cmake.hpp"
#include <functional>
#include <optional>
#include <set>
#include <vector>

namespace cmake2spm {

// Return all descendants of an ordinary local static library with only
// proven PRIVATE source links and direct native math links. The caller's
// loader is responsible for proving ownership of each concrete target.
std::optional<std::set<std::string>> prove_forwarded_source_graph(
    const std::string &root, const std::function<std::optional<Json>(const std::string &)> &read_target);

// Flatten a local INTERFACE-only forwarding tree into its ordered, unique
// concrete static target IDs. The loader must prove target ownership and
// absence of unrepresented usage requirements.
std::optional<std::vector<std::string>> prove_forwarded_interface_tree(
    const std::string &root, const std::function<std::optional<Json>(const std::string &)> &read_target);

} // namespace cmake2spm
