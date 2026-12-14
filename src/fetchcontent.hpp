#pragma once

#include "conversion.hpp"

#include <optional>

namespace cmake2spm {

struct FetchContentSource {
    fs::path source;
    fs::path build;
};

std::string acquire_fetchcontent(const fs::path &root, const fs::path &cmake_root, const Strings &defines);

std::optional<FetchContentSource> prepare_fetchcontent(const std::string &spec, const fs::path &root,
                                                      const fs::path &build, Strings &defines);

} // namespace cmake2spm
