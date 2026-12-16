#pragma once

#include "conversion.hpp"

#include <optional>
#include <map>

namespace cmake2spm {

struct PackageMapping {
    std::string cmake_target, url, version, product, identity;
};

struct BinaryMapping {
    std::string name;
    fs::path path;
    std::string url, checksum;
    fs::path verification_zip;
};
struct PackageMappings {
    std::optional<PackageMapping> package;
    std::map<std::string, BinaryMapping> binaries;
};
struct BinarySlice { fs::path archive, headers; };
std::string macos_binary_architecture(const fs::path &build);
BinarySlice read_macos_binary_slice(const fs::path &bundle, const std::string &architecture);
PackageMappings read_package_map(const fs::path &path);

} // namespace cmake2spm
