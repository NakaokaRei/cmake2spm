#pragma once

#include "cmake.hpp"
#include "fetchcontent.hpp"
#include "manifest.hpp"
#include "package_map.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>

namespace cmake2spm {

struct ArchivePackInput { fs::path archive, headers; };

// Conversion-wide, evaluated destination and binary mapping inputs.
struct BinaryLinkContext {
    const Options &options;
    const fs::path &root;
    const std::string &selected_id;
    const std::map<std::string, BinaryMapping> &binaries;
    const std::vector<FetchContentSource> &fetched;
    const std::optional<IosDestination> &ios;
    const VerifiedMacosToolchain &toolchain;
    const std::string &binary_arch;
    AppleBinaryPlatform apple_platform;
    const std::string &macos_minimum;
    bool mapped_ios, reused_ios_bundle, uses_dynamic_macos_bundle;
    std::function<void(const fs::path &)> reject_resource_archive;
};

// Results shared by all converted source targets.
struct BinaryLinkState {
    std::map<fs::path, BinarySlice> &slices;
    std::map<fs::path, ArchivePackInput> &archives_to_pack;
    std::map<std::string, std::string> &used_binaries;
    std::set<std::string> &names;
    std::set<fs::path> &used_payloads;
};

// Facts collected while evaluating links for one source target.
struct TargetBinaryLinks {
    std::set<fs::path> used_raw_links, required_archive_headers;
    std::map<std::string, std::size_t> binary_links;
    std::map<fs::path, std::pair<std::size_t, bool>> binary_includes;
    std::set<fs::path> outward_binary_includes;
    std::map<fs::path, bool> implicit_xcframework_headers;
    fs::path implicit_dynamic_framework;
};

class TargetBinaryLinker {
public:
    TargetBinaryLinker(const BinaryLinkContext &context, BinaryLinkState &state,
                       TargetBinaryLinks &links, const Json &target,
                       const std::string &id, const std::string &type,
                       bool object_edge, Target &result, const Json &public_compile);
    fs::path add_raw(const fs::path &archive, const std::string &key_name);
    void add_named(const Json &imported, const BinaryMapping &binary,
                   const std::string &dependency_id, std::size_t site, bool forwarded);
    bool one_edge_at(const char *key, const std::string &dependency, std::size_t site) const;
    bool publishes_binary_headers(const std::string &dependency, std::size_t site) const;

private:
    const BinaryLinkContext &context;
    BinaryLinkState &state;
    TargetBinaryLinks &links;
    const Json &target;
    const std::string &id, &type;
    bool object_edge;
    Target &result;
    const Json &public_compile;
};

} // namespace cmake2spm
