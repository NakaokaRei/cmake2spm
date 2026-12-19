#pragma once

#include "cmake.hpp"
#include "package_map.hpp"

#include <map>
#include <utility>
#include <vector>

namespace cmake2spm {
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_ios_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, bool forward_private_interfaces);
int run_xcframework_command(int argc, char **argv);
void pack_static_xcframework(const fs::path &output, const fs::path &archive,
                             const fs::path &headers, AppleBinaryPlatform platform);
void combine_single_slice_ios_xcframeworks(const fs::path &output, const fs::path &device,
                                           const fs::path &simulator);
}
