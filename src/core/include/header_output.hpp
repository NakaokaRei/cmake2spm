#pragma once

#include "narrow_layout.hpp"

namespace cmake2spm {

struct SourcePackageFiles {
    const fs::path &root, &manifest, &auxiliary, &header_root, &private_product_directory;
    bool needs_auxiliary, narrow_public_graph, narrow_public_cxx;
    std::size_t narrow_hidden_target_count;
    bool has_private_nodes;
    bool generate_module, export_headers, multiple_products;
    const std::string &modulemap, &umbrella_name, &selected_id;
    const std::map<fs::path, fs::path> &exports;
    const std::map<std::string, Target> &converted;
    const TargetHeaderFiles &staged_public_headers;
    const std::set<std::string> &public_roots;
    const NarrowLayoutPlan &narrow_layout;
    const std::map<std::string, std::string> &private_product_facades;
    bool plain_installed_headers = false;
    Strings public_header_preludes;
};

// Only explicitly requested ordinary C standard headers may be emitted.
void validate_public_header_preludes(const Strings &preludes);
// Generate an explicit Clang module containing a single existing entry header.
std::string explicit_module_header_map(const fs::path &root, const Target &target,
                                       const std::string &entry);
void validate_prelude_exports(const std::map<fs::path, fs::path> &headers);

// Materialize the verified header plan and commit the manifest last.
// Staged conversions are protected by the caller's directory transaction.
void write_source_package_files(const SourcePackageFiles &files, const std::string &output);

} // namespace cmake2spm
