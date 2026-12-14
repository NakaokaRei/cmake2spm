#pragma once

#include "conversion.hpp"

#include <vector>

namespace cmake2spm {

struct FetchContentSource {
    fs::path source;
    fs::path build;
};

Strings acquire_fetchcontent(const fs::path &root, const fs::path &cmake_root, const Strings &defines);

std::vector<FetchContentSource> prepare_fetchcontent(const Strings &specs, const fs::path &root,
                                                      const fs::path &build, Strings &defines);

} // namespace cmake2spm
