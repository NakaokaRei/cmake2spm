#pragma once

#include "cmake.hpp"

namespace cmake2spm {

// Verify a configure-written CMake script contains only literal source
// and header lists, and that the C source list equals the evaluated target.
// The generated script is not copied into the package.
bool verify_generated_source_list(const fs::path &script, const std::string &written,
                                  const fs::path &target_source_dir, const std::set<fs::path> &sources);

} // namespace cmake2spm
