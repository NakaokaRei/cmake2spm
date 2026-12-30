#pragma once

#include "cmake.hpp"
#include "manifest.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <utility>

namespace cmake2spm {

using SourceHeaderLinkSites = std::map<std::pair<std::string, std::string>, std::size_t>;

// Use only the evaluated direct CMake link and matching compile/interface provenance.
bool is_proven_public_source_link(const Json &target, const Json &link);

// Narrow source-layout selection: the existing strict graph validation still runs.
bool has_proven_public_link_in_static_source_graph(const std::set<std::string> &roots,
    const std::function<std::optional<Json>(const std::string &)> &read_target);

// Read-only preflight for a provably eligible staged multiple-product layout.
enum class ScopedSourceLayout { none, public_dependencies, private_dependencies };
ScopedSourceLayout infer_scoped_source_layout(const std::set<std::string> &roots,
    const fs::path &root, const fs::path &build_root,
    const std::function<std::optional<Json>(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, std::set<fs::path>> &configured_proofs = {});

struct ScopedPrivateHeaderNode {
    std::map<std::string, std::size_t> owner_link_sites;
};

std::map<std::string, ScopedPrivateHeaderNode> plan_scoped_private_header_nodes(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::string &selected_id);

std::map<std::string, ScopedPrivateHeaderNode> plan_scoped_private_header_nodes_for_roots(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::set<std::string> &selected_ids);

// A selected target reached exclusively by PRIVATE links can be exposed by
// a separate public facade. Retain all other roots in the PUBLIC graph.
std::set<std::string> selected_private_source_products(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::set<std::string> &selected_ids);

// Conversion must reject cycles before validating the evaluated public graph.
void validate_narrow_public_header_graph(
    std::map<std::string, Target> &converted,
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const std::map<std::pair<std::string, std::string>, std::size_t> &public_source_links,
    const std::map<std::string, fs::path> &original_public_headers,
    const std::string &selected_id, const std::string &public_cxx_standard, const fs::path &root,
    const std::function<Json(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, ScopedPrivateHeaderNode> &private_nodes = {});

void validate_narrow_public_header_graph_for_roots(
    std::map<std::string, Target> &converted,
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_source_links,
    const std::map<std::string, fs::path> &original_public_headers,
    const std::set<std::string> &selected_ids, const std::string &public_cxx_standard, const fs::path &root,
    const std::function<Json(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, ScopedPrivateHeaderNode> &private_nodes = {},
    const std::set<std::string> &selected_private_products = {},
    const fs::path &build_root = {},
    const std::map<std::string, std::set<fs::path>> &configured_proofs = {});

} // namespace cmake2spm
