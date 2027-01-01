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
// absence of unrepresented usage requirements. Imported static leaves are
// rejected unless the caller independently authorizes their exact mapping.
std::optional<std::vector<std::string>> prove_forwarded_interface_tree(
    const std::string &root, const std::function<std::optional<Json>(const std::string &)> &read_target,
    const std::function<bool(const std::string &, const Json &)> &allow_imported_leaf = {});

// Verify that a static leaf's only build dependencies are the explicitly
// authorized order-only utilities. The caller independently proves the
// configured inputs and analyzes each utility's direct consumer.
bool prove_forwarded_utility_leaf(const Json &node,
    const std::function<bool(const std::string &)> &allow_utility);

} // namespace cmake2spm
