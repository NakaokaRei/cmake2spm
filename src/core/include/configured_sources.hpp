#pragma once

#include "cmake.hpp"

namespace cmake2spm {

struct ConfiguredSourcePlan {
    Strings headers;
    Strings sources;
};

// A standalone C or C++ library whose complete evaluated source and header inputs
// already exist in one public build include directory after configure.
std::optional<ConfiguredSourcePlan> infer_configured_source_layout(
    const Json &target, const fs::path &root, const fs::path &build_root);

} // namespace cmake2spm
