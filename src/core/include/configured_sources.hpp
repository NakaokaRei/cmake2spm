#pragma once

#include "cmake.hpp"

namespace cmake2spm {

struct ConfiguredCSourcePlan {
    Strings headers;
    Strings sources;
};

// A standalone C library whose complete evaluated C and header inputs
// already exist in one public build include directory after configure.
std::optional<ConfiguredCSourcePlan> infer_configured_c_source_layout(
    const Json &target, const fs::path &root, const fs::path &build_root);

} // namespace cmake2spm
