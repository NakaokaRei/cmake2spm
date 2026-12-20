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
    bool ios_dynamic_framework = false;
    bool macos_dynamic_framework = false;
};
struct PackageMappings {
    std::optional<PackageMapping> package;
    std::map<std::string, BinaryMapping> binaries;
};
enum class AppleBinaryPlatform { macos, ios_device, ios_simulator };
struct BinarySlice { fs::path archive, headers; };
struct VerifiedMacosToolchain { fs::path sdk_root; std::string minimum; };
std::string macos_binary_architecture(const fs::path &build, VerifiedMacosToolchain *toolchain = nullptr,
                                     bool require_verified_toolchain = false);
BinarySlice read_macos_binary_slice(const fs::path &bundle, const std::string &architecture);
BinarySlice read_apple_binary_slice(const fs::path &bundle, AppleBinaryPlatform platform,
                                    const std::string &architecture);
AppleBinaryPlatform detect_thin_apple_archive_platform(const fs::path &archive);
void verify_thin_apple_archive(const fs::path &archive, AppleBinaryPlatform platform,
                               const std::string &deployment_minimum = {});
void verify_thin_ios_framework_binary(const fs::path &binary, AppleBinaryPlatform platform,
                                      const std::string &deployment_minimum,
                                      const std::string &framework_name);
fs::path verify_ios_dynamic_bundle(const fs::path &bundle, AppleBinaryPlatform destination,
                                  const std::string &deployment_minimum, const std::string &name);
PackageMappings read_package_map(const fs::path &path);

fs::path verify_macos_dynamic_bundle(const fs::path &bundle, const std::string &deployment_minimum,
                                    const std::string &name);

} // namespace cmake2spm
