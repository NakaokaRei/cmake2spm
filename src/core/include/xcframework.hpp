#pragma once

#include "package_map.hpp"

namespace cmake2spm {
int run_xcframework_command(int argc, char **argv);
void pack_static_xcframework(const fs::path &output, const fs::path &archive,
                             const fs::path &headers, AppleBinaryPlatform platform);
void combine_single_slice_ios_xcframeworks(const fs::path &output, const fs::path &device,
                                           const fs::path &simulator);
}
