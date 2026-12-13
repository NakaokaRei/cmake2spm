#pragma once

#include "conversion.hpp"

#include <nlohmann/json.hpp>
#include <set>

namespace cmake2spm {

using Json = nlohmann::json;

void configure(const fs::path &source, const fs::path &build, const Strings &defines,
               bool diagnostics_to_stderr = false);
Json read_configuration(const fs::path &reply, const std::string &requested);
fs::path reply_file(const fs::path &reply, const Json &entry);
Json read_reply(const fs::path &path);
bool populated(const Json &obj, const std::string &key);
Strings split_flags(const std::string &flags);
void strip_native_arch(Strings &flags);
void validate_shared_link(const Json &link);
fs::path read_static_archive(const Json &target, const fs::path &build_root);
void validate_executable_link(const Json &link, const fs::path &build_root,
                              const fs::path &expected_archive);
std::set<fs::path> read_object_artifacts(const Json &target, const fs::path &build_root);

} // namespace cmake2spm
