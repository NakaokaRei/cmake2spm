#pragma once

#include "conversion.hpp"

#include <vector>

namespace cmake2spm {

struct FetchContentSource {
    fs::path source;
    fs::path build;
    bool binary_only = false;
};

Strings acquire_fetchcontent(const fs::path &root, const fs::path &cmake_root, const Strings &defines,
                              const std::vector<fs::path> &explicit_archives);

std::vector<FetchContentSource> prepare_fetchcontent(const Strings &specs, const fs::path &root,
                                                      const fs::path &build, Strings &defines,
                                                     const std::vector<fs::path> &explicit_archives);

} // namespace cmake2spm
