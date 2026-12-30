#pragma once

#include "cmake.hpp"
#include "target_exclusions.hpp"

namespace cmake2spm {

// Record source and installer inputs from the evaluated CMake configuration.
// An opaque installer prevents inference rather than guessing about data.
bool protect_localization_inputs(TargetExclusions &exclusions, const Json &configuration,
    const Json &target, const fs::path &reply, const fs::path &root, const fs::path &cmake_root);

} // namespace cmake2spm
