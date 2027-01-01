#pragma once

#include "target_compilation.hpp"
#include "target_selection.hpp"
#include "header_utility.hpp"
#include "public_headers.hpp"

namespace cmake2spm {

struct TargetGraphContext {
    const TargetSelection &selection;
    const BinaryLinkContext &binary;
    const CompilationContext &compilation;
    const fs::path &auxiliary, &header_root;
    const std::optional<PackageMapping> &package_map;
    const Json &configuration;
    const std::string &generator;
    const std::map<fs::path, std::string> &raw_binary_paths;
    const std::map<std::string, std::set<fs::path>> &supplied_headers;
    const MaterializedHeaderUtilities &built_header_utilities;
    const std::map<std::string, std::set<fs::path>> &configured_header_proofs;
    const std::map<std::string, std::map<fs::path, fs::path>> &installed_header_groups;
    std::function<bool(const std::string &)> has_interface_proof, has_utility_interface_proof;
    std::function<void(const std::string &)> prove_header_only_interface;
};

struct TargetGraphState {
    std::map<std::string, Target> &converted;
    std::map<fs::path, std::set<std::string>> &fetched_ids;
    fs::path &fetch_generated_include;
    std::set<fs::path> &product_header_roots;
    std::set<std::string> &used_header_utilities;
    std::vector<Json> &public_interface_nodes;
    bool &processed_forwarder;
    std::optional<std::size_t> &executable_header_link_site;
    fs::path &executable_header_root;
    std::string &executable_header_owner;
    std::string &mapped_package_id, &system_sqlite3_id, &system_zlib_id;
    std::map<std::string, std::set<std::string>> &narrow_private_links, &fetch_link_graph,
        &direct_dependencies;
    SourceHeaderLinkSites &narrow_private_sites;
};

// Evaluate each source target at most once; preserve direct-link provenance
// and reject cycles before any package layout/emission step.
class TargetGraphAnalyzer {
public:
    TargetGraphAnalyzer(const TargetGraphContext &context, TargetGraphState &state,
                        BinaryLinkState &binary_state, CompilationState &compilation_state)
        : context(context), state(state), binary_state(binary_state), compilation_state(compilation_state) {}

    const Target &analyze(const std::string &id, bool object_edge);

private:
    const TargetGraphContext &context;
    TargetGraphState &state;
    BinaryLinkState &binary_state;
    CompilationState &compilation_state;
    std::set<std::string> active;
    std::map<std::string, bool> fetched_public_graph_proofs;
    Strings active_path;
};

} // namespace cmake2spm
