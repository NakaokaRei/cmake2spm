#pragma once

#include "public_headers.hpp"

namespace cmake2spm {

using TargetHeaderFiles = std::map<std::string, std::map<fs::path, fs::path>>;
using PortablePathKey = fs::path (*)(const fs::path &);

struct NarrowLayoutGraph {
    bool multiple_products, hidden_graph, public_graph;
    const std::set<std::string> &hidden_targets;
    std::map<std::string, std::set<std::string>> &private_links;
    const std::map<std::string, std::set<std::string>> &direct_dependencies;
    const std::map<std::string, ScopedPrivateHeaderNode> &private_nodes;
    const TargetHeaderFiles &private_headers;
    const std::vector<fs::path> &public_header_roots;
};

struct NarrowLayoutPlan {
    std::map<fs::path, fs::path> header_parents, private_copies;
    std::map<fs::path, std::string> module_maps;
    std::set<fs::path> private_parents;
};

// Identify non-product targets only if every emitted dependency is a proven
// direct PRIVATE link and the selected products account for the whole graph.
std::set<std::string> infer_private_hidden_targets(
    const std::map<std::string, Target> &converted, const std::set<std::string> &roots,
    std::map<std::string, std::set<std::string>> &private_links,
    const std::map<std::string, std::set<std::string>> &direct_dependencies);

// Assign per-target source directories and plan scoped header staging.
void apply_narrow_target_layout(const fs::path &root, std::map<std::string, Target> &converted,
                                const NarrowLayoutGraph &graph, NarrowLayoutPlan &plan,
                                PortablePathKey portable_key);

// Expose selected implementation-only targets through a separate facade product.
void plan_private_product_facades(const fs::path &root, const fs::path &private_product_directory,
    std::map<std::string, Target> &converted, const std::set<std::string> &selected_private_products,
    const TargetHeaderFiles &private_headers, TargetHeaderFiles &staged_public_headers,
    std::set<std::string> &public_roots, Strings &product_ids,
    std::map<fs::path, std::string> &narrow_module_maps,
    std::map<std::string, std::string> &private_product_facades, PortablePathKey portable_key);

} // namespace cmake2spm
