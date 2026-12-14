#pragma once

#include "conversion.hpp"

#include <optional>

namespace cmake2spm {

struct FetchContentSource {
    fs::path source;
    fs::path build;
};

std::optional<FetchContentSource> prepare_fetchcontent(const std::string &spec, const fs::path &root,
                                                      const fs::path &build, Strings &defines);

} // namespace cmake2spm
