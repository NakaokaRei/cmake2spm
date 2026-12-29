#pragma once

#include "conversion.hpp"

#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <vector>

namespace cmake2spm {

using Json = nlohmann::json;

void configure(const fs::path &source, const fs::path &build, const Strings &defines,
               bool diagnostics_to_stderr = false, const fs::path &trace = {});
void build_cmake_utility(const fs::path &build, const std::string &target,
                         const std::string &configuration, bool diagnostics_to_stderr);
void verify_git_snapshot(const fs::path &source, const std::string &commit, const std::string &url);
void verify_binary_zip(const fs::path &archive, const fs::path &bundle, const std::string &checksum);
Json read_plist_json(const fs::path &plist);
Json read_configuration(const fs::path &reply, const std::string &requested,
                        std::string *generator = nullptr, const char *interface_option = nullptr);
Json read_file_api_index(const fs::path &reply);
Strings infer_configured_headers(const Json &target, const fs::path &root,
                                 const fs::path &cmake_root, const fs::path &build_root);
fs::path read_public_include(const Json &target, const fs::path &root, const fs::path &build_root,
                             const std::set<fs::path> *approved_build_headers = nullptr);
fs::path reply_file(const fs::path &reply, const Json &entry);
Json read_reply(const fs::path &path);
bool populated(const Json &obj, const std::string &key);
bool plain_imported_zlib(const Json &target);
bool sqlite_import_name(const std::string &name);
void add_sqlite_probe(const fs::path &build, Strings &defines);
fs::path verify_system_sqlite(const Json &target, const fs::path &build, const std::string &configuration);
bool plain_imported_library(const Json &target);
void add_interface_probe(const fs::path &build, Strings &defines, bool public_headers);
bool is_direct_link(const Json &target, const Json &link);
Strings split_flags(const std::string &flags);
struct IosDestination {
    fs::path sdk_root;
    std::string minimum;
    bool simulator;
};
#if defined(__APPLE__)
fs::path verify_native_macos_toolchain(const fs::path &build, const std::string &architecture,
                                      const std::string &requested_sdk);
#endif
std::optional<IosDestination> read_inferred_ios_destination(const fs::path &build);
void strip_native_arch(Strings &flags);
std::string normalize_macos_deployment_target(const std::string &version);
void strip_verified_macos_toolchain_flags(Strings &flags, const fs::path &sdk_root,
                                          const std::string &minimum = {});
void strip_verified_ios_flags(Strings &flags, const fs::path &sdk_root,
                              const std::string &minimum, bool simulator);
void validate_shared_link(const Json &link);
fs::path read_static_archive(const Json &target, const fs::path &build_root);
void validate_executable_link(const Json &target, const fs::path &build_root,
                              const std::string &generator, const std::vector<fs::path> &archives);
std::set<fs::path> read_object_artifacts(const Json &target, const fs::path &build_root);

} // namespace cmake2spm
