#pragma once

#include "cmake.hpp"
#include "package_map.hpp"

#include <map>
#include <utility>
#include <vector>

namespace cmake2spm {

// For macOS static reuse, a nonempty deployment minimum also requires the
// exact selected arm64 slice, module map and compatible Mach-O members.
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_apple_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, bool forward_private_interfaces,
    bool allow_dynamic = false, const std::string &macos_minimum = {}, bool allow_proven_raw_archives = false);

// Discover named imports through flat or nested PRIVATE forwarding wrappers. The
// ordinary target graph subsequently proves the complete link/usage shape.
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_macos_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, const std::string &minimum);

// Discover multi-leaf or nested wrapper imports for a selected iOS graph. Existing
// single direct imported leaves use infer_existing_apple_bundles as before.
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_ios_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, AppleBinaryPlatform platform,
    const std::string &minimum);

} // namespace cmake2spm
