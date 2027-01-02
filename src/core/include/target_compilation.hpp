#pragma once

#include "binary_links.hpp"
#include "inferred_archive.hpp"

namespace cmake2spm {

// Evaluated CMake configuration and staged input locations shared by targets.
struct CompilationContext {
    const Options &options;
    const fs::path &root, &cmake_root, &build_root, &reply;
    const std::string &selected_id;
    const std::optional<IosDestination> &ios;
    const VerifiedMacosToolchain &toolchain;
    const std::vector<FetchContentSource> &fetched;
    const std::map<std::string, Json> &entries;
    const std::map<std::string, BinaryMapping> &binaries;
    const std::map<fs::path, fs::path> &staged_sources, &exports;
    const std::set<fs::path> &approved_headers;
    const std::vector<Json> &public_interface_nodes;
    const std::map<fs::path, std::set<std::string>> &fetched_ids;
    const fs::path &fetch_generated_include, &executable_header_root;
    const std::string &executable_header_owner;
    const std::optional<std::size_t> &executable_header_link_site;
    const InferredArchives &inferred_archives;
    bool export_headers, has_fetch, fetch_header_executable, reused_ios_bundle;
    std::function<void(const fs::path &, const char *)> reject_exclusion;
};

// Cross-target consistency checks and verified public header propagation.
struct CompilationState {
    std::string &cxx_standard;
    std::set<std::string> &c_dialects, &converted_sources, &edited_definitions;
    std::set<fs::path> &used_generated_sources;
    bool &fetch_generated_used_by_owner, &executable_header_used;
    std::map<std::string, std::map<fs::path, bool>> &public_binary_headers;
    std::map<std::string, std::set<fs::path>> &public_implicit_xcframework_headers,
        &verified_implicit_xcframework_headers;
};

// Facts already proven by the target's object and dependency-link analysis.
struct TargetCompilationInputs {
    const Json &target;
    const std::string &id, &type;
    bool object_edge, is_fetched;
    const FetchContentSource *origin;
    const std::set<std::string> &object_ids;
    const std::set<fs::path> &required_prebuilt_headers, &raw_bundle_headers;
    const TargetBinaryLinks &binary;
    const std::map<fs::path, std::pair<std::size_t, bool>> &inherited_binary_includes;
    const std::set<fs::path> &inherited_implicit_xcframework_headers;
    const std::map<fs::path, std::size_t> &forwarded_raw_headers;
    const fs::path &system_sqlite_include;
    const std::map<fs::path, bool> &mapped_includes;
    const std::set<std::size_t> &mapped_link_sites, &fetch_link_sites;
    const std::map<std::string, std::size_t> &fetch_direct_link_sites;
    std::optional<std::pair<fs::path, std::size_t>> native_zlib_include;
};

// Do not emit a library target that SwiftPM would infer to be executable.
void validate_swiftpm_source_filename(const fs::path &path, bool executable,
                                      const std::string &target_name);

// Render supported compile groups, source inputs and compiler settings.
void analyze_target_compilation(const CompilationContext &context, CompilationState &state,
                                const TargetCompilationInputs &inputs, Target &result);

} // namespace cmake2spm
