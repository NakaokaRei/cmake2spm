#pragma once

#include "conversion.hpp"

#include <optional>

namespace cmake2spm {

struct PackageMapping {
    std::string cmake_target, url, version, product, identity;
};

std::optional<PackageMapping> read_package_map(const fs::path &path);

} // namespace cmake2spm
