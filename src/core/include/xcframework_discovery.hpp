#pragma once

#include "cmake.hpp"
#include "package_map.hpp"

#include <map>
#include <utility>
#include <vector>

namespace cmake2spm {

std::vector<std::pair<std::string, BinaryMapping>> infer_existing_ios_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, bool forward_private_interfaces,
    bool allow_dynamic = false);

// Discover named imports through flat or nested PRIVATE forwarding wrappers. The
// ordinary target graph subsequently proves the complete link/usage shape.
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_macos_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, const std::string &minimum);

} // namespace cmake2spm
