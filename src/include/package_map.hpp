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
    fs::path verification_zip, archive_headers;
    bool linux_artifact = false;
};
struct PackageMappings {
    std::optional<PackageMapping> package;
    std::map<std::string, BinaryMapping> binaries;
};
enum class AppleBinaryPlatform { macos, ios_device, ios_simulator };
struct BinarySlice { fs::path archive, headers; };
struct VerifiedMacosToolchain { fs::path sdk_root; std::string minimum; };
std::string macos_binary_architecture(const fs::path &build, VerifiedMacosToolchain *toolchain = nullptr);
BinarySlice read_macos_binary_slice(const fs::path &bundle, const std::string &architecture);
BinarySlice read_apple_binary_slice(const fs::path &bundle, AppleBinaryPlatform platform,
                                    const std::string &architecture);
AppleBinaryPlatform detect_thin_apple_archive_platform(const fs::path &archive);
void verify_thin_apple_archive(const fs::path &archive, AppleBinaryPlatform platform,
                               const std::string &deployment_minimum = {});
PackageMappings read_package_map(const fs::path &path);

} // namespace cmake2spm
