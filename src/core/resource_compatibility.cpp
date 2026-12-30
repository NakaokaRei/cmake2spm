#include "resource_compatibility.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>

namespace cmake2spm {
namespace {
std::string lowercase(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

std::string resource_path_key(const fs::path &path) {
    return lowercase(path.lexically_normal().generic_string());
}
} // namespace

ResourceCompatibility::ResourceCompatibility(bool enabled, const fs::path &root, const Strings &requested,
                                             const PackageMappings &mappings)
    : enabled_(enabled), root_(root), requested_(requested) {
    if (!enabled_) return;
    if (mappings.package)
        fail("Resources with --package-map require binaryTarget mappings, not Swift package products.");
    for (const auto &path : requested_) local_paths_.insert(resource_path_key(path));
    for (const auto &[key, binary] : mappings.binaries) {
        if (!binary.url.empty())
            fail("Resources require a local XCFramework binaryTarget mapping.");
        reject_bundle(binary.path);
    }
}

void ResourceCompatibility::reject_tree(const fs::path &relative, const char *message) const {
    const auto prefix = resource_path_key(relative) + "/";
    const auto entry = local_paths_.lower_bound(prefix);
    if (entry != local_paths_.end() && entry->rfind(prefix, 0) == 0)
        fail(std::string(message) + *entry);
}

void ResourceCompatibility::reject_bundle(const fs::path &bundle) const {
    reject_tree(bundle, "Runtime resource overlaps an XCFramework mapping: ");
}

void ResourceCompatibility::reject_fetched_tree(const fs::path &source) const {
    reject_tree(source.lexically_relative(root_), "Runtime resource overlaps a FetchContent source tree: ");
}

void ResourceCompatibility::reject_archive(const fs::path &archive) const {
    if (enabled_ && within(root_, archive) &&
        local_paths_.count(resource_path_key(archive.lexically_relative(root_))))
        fail("Runtime resource overlaps a linked binary archive: " + archive.lexically_relative(root_).generic_string());
}

void ResourceCompatibility::validate_targets(const std::string &module_name,
    const std::map<std::string, BinaryMapping> &binaries,
    const std::map<std::string, Target> &converted,
    const std::set<std::string> &converted_sources) const {
    if (!enabled_) return;
    const auto resource_name = lowercase(module_name + "Resources");
    for (const auto &[key, binary] : binaries)
        if (lowercase(binary.name) == resource_name)
            fail("Resource module name collides with a mapped binary target: " + binary.name);
    std::set<std::string> compiled_paths;
    for (const auto &source : converted_sources) compiled_paths.insert(lowercase(source));
    for (const auto &requested : requested_)
        if (compiled_paths.count(lowercase(requested)))
            fail("Runtime resource overlaps a compiled source: " + requested);
    for (const auto &[id, target] : converted) {
        if (target.dynamic && !binaries.empty())
            fail("Runtime resources with a mapped binary require local static libraries.");
        if (target.executable || !target.object_artifacts.empty() ||
            (target.dynamic && converted.size() != 1))
            fail("Runtime resources require local static libraries or one standalone shared library.");
        if (lowercase(target.name) == resource_name)
            fail("Resource module name collides with a converted CMake target: " + target.name);
    }
}

} // namespace cmake2spm
