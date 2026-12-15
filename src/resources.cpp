#include "resources.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {

ResourcePlan::ResourcePlan(const fs::path &root, const Strings &paths) {
    const auto target = root / resource_target_directory;
    if (exists_any(target)) fail("SwiftPMResources already exists; refusing to overwrite it.");
    static const std::regex safe_component("[A-Za-z0-9_][A-Za-z0-9_.-]*");
    const std::set<std::string> supported{".bin", ".cfg", ".csv", ".dat", ".db", ".ini",
                                          ".jpeg", ".jpg", ".json", ".png", ".txt", ".xml", ".yaml", ".yml"};
    std::map<std::string, fs::path> folded_paths;
    std::set<fs::path> requested_files;
    const auto data = snapshot.path / "Data";
    for (const auto &requested : paths) {
        const fs::path relative = requested;
        const auto path = root / relative;
        if (relative.empty() || relative.is_absolute() || relative.generic_string() != requested ||
            !within(root, path))
            fail("Resource must name a relative project file: " + requested);
        fs::path prefix;
        for (const auto &component : relative) {
            if (!std::regex_match(component.string(), safe_component))
                fail("Invalid or non-portable resource path: " + requested);
            prefix /= component;
            auto folded = prefix.generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto [previous, inserted] = folded_paths.emplace(folded, prefix);
            if (!inserted && previous->second != prefix)
                fail("Case-insensitive resource path collision: " + requested);
        }
        if (!supported.count(relative.extension().string()))
            fail("Unsupported runtime resource type: " + requested);
        if (!requested_files.insert(relative).second)
            fail("Duplicate runtime resource: " + requested);
        if (path != fs::weakly_canonical(path) || !fs::is_regular_file(path))
            fail("Resource must be an existing regular project file before CMake runs: " + requested);
        const auto destination = data / relative;
        fs::create_directories(destination.parent_path());
        fs::copy_file(path, destination);
    }
}

void ResourcePlan::write_target(const fs::path &root) const {
    const auto target = root / resource_target_directory;
    if (!fs::create_directory(target)) fail("Cannot reserve SwiftPMResources.");
    fs::copy(snapshot.path / "Data", target / "Data", fs::copy_options::recursive);
    create_file(target / "Resources.swift", R"swift(import Foundation

public enum Resources {
    public static var directory: URL? {
        Bundle.module.resourceURL?.appendingPathComponent("Data", isDirectory: true)
    }
}
)swift");
}

} // namespace cmake2spm
