#pragma once

#include "conversion.hpp"

#include <optional>
#include <map>

namespace cmake2spm {

struct PackageMapping {
    std::string cmake_target, url, version, product, identity;
};

struct BinaryMapping { std::string name; fs::path path; };
struct PackageMappings {
    std::optional<PackageMapping> package;
    std::map<std::string, BinaryMapping> binaries;
};
PackageMappings read_package_map(const fs::path &path);

} // namespace cmake2spm
