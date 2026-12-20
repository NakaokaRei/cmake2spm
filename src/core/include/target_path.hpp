#pragma once
#include <algorithm>
#include <filesystem>
#include <optional>
#include <vector>

namespace cmake2spm {
namespace fs = std::filesystem;

// Inputs are package-relative directories already resolved by CMake analysis.
// Returning no path preserves the original SwiftPM target root.
inline std::optional<fs::path> common_target_directory(const std::vector<fs::path> &directories) {
    if (directories.empty()) return std::nullopt;
    fs::path candidate;
    bool first = true;
    for (const auto &directory : directories) {
        if (directory.empty() || directory == "." || directory.has_root_path() ||
            directory != directory.lexically_normal() ||
            std::any_of(directory.begin(), directory.end(),
                        [](const fs::path &component) {
                            return component.empty() || component == "." || component == "..";
                        }))
            return std::nullopt;
        if (first) {
            candidate = directory;
            first = false;
            continue;
        }
        const auto shared = std::mismatch(candidate.begin(), candidate.end(),
                                          directory.begin(), directory.end()).first;
        fs::path prefix;
        for (auto it = candidate.begin(); it != shared; ++it) prefix /= *it;
        if (prefix.empty()) return std::nullopt;
        candidate = prefix;
    }
    return candidate;
}
}
