#pragma once

#include "conversion.hpp"

#include <nlohmann/json.hpp>

namespace cmake2spm {

using Json = nlohmann::json;

void configure(const fs::path &source, const fs::path &build, const Strings &defines);
fs::path find_reply_index(const fs::path &reply);
fs::path reply_file(const fs::path &reply, const Json &entry);
Json read_reply(const fs::path &path);
bool populated(const Json &obj, const std::string &key);
Strings split_flags(const std::string &flags);
void strip_native_arch(Strings &flags);

} // namespace cmake2spm
