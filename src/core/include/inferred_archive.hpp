#pragma once

#include <filesystem>
#include <set>
#include <map>
#include <vector>
#include <string>
#include <nlohmann/json.hpp>

namespace cmake2spm {
struct Options;
bool bare_staged_apple_archive_options(const Options &options);
// Read-only proof for automatic native Apple archive mode. Never acquire or
// build dependencies, and leave unsupported projects on the default path.
bool can_infer_native_apple_archives(const Options &options,
    const std::filesystem::path &root, const std::filesystem::path &build);
struct InferredArchive {
    std::filesystem::path archive, headers_root;
    std::set<std::filesystem::path> exported_headers;
    std::string module, generated_modulemap;
    bool directory_headers = false;
    std::set<std::string> owners; // Source targets independently proven to link this archive.
};

using InferredArchives = std::map<std::string, InferredArchive>;
void validate_inferred_archive_set(const InferredArchives &archives,
                                   const std::set<std::string> &consumer_modules);
// Prove no collisions between raw archive modules and existing bundle headers.
InferredArchives infer_mixed_private_archives(
    const std::filesystem::path &root, const std::filesystem::path &build_root,
    const std::filesystem::path &reply, const nlohmann::json &owner,
    const std::map<std::string, nlohmann::json> &abstract_entries,
    const std::string &configuration_name, const std::string &consumer_module,
    const std::string &selected_id);
void validate_mixed_archive_headers(const InferredArchives &archives,
    const std::map<std::string, std::filesystem::path> &existing_headers,
    const std::string &consumer_module);
void merge_inferred_archive_owner(InferredArchives &archives, InferredArchives owner_archives,
                                  const std::string &owner);


// UNKNOWN IMPORTED targets do not report artifacts through the File API.
// Prove a single canonical archive from expanded property writes in the
// ordinary CMake configure, without injecting a project hook.
nlohmann::json resolve_unknown_archive(const nlohmann::json &target,
                                       const std::filesystem::path &build,
                                       const std::string &configuration);


InferredArchive infer_private_archive(const std::filesystem::path &source,
                                      const nlohmann::json &consumer,
                                      const nlohmann::json &imported,
                                      bool allow_cxx_module_map = false);
InferredArchives infer_private_archives(const std::filesystem::path &source,
                                        const nlohmann::json &consumer,
                                        const std::vector<nlohmann::json> &imports,
                                        const std::string &consumer_module,
                                        bool allow_cxx_module_map = false);
}
