#pragma once

#include "cmake.hpp"

namespace cmake2spm {

struct MaterializedHeaderUtilities {
    std::string owner;
    std::set<std::string> ids;
    std::set<fs::path> rules;
    Strings inferred_headers, inferred_prebuilt;
};

// Explicit, evaluated order-only CMake utility graphs. Run only in a disposable
// conversion tree, then require unchanged source and File API metadata.
MaterializedHeaderUtilities materialize_header_utilities(const Options &options,
    const fs::path &root, const fs::path &cmake_root, const fs::path &build_root);

} // namespace cmake2spm
