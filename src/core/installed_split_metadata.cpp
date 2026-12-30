#include "installed_split_metadata.hpp"
#include "files.hpp"

#include <algorithm>
#include <regex>

namespace cmake2spm {
namespace {

bool regular(const fs::path &path) {
    return fs::is_regular_file(path) && path == fs::canonical(path);
}

bool relative_path(const fs::path &path) {
    return !path.empty() && !path.is_absolute() && path == path.lexically_normal() &&
           std::find(path.begin(), path.end(), "..") == path.end();
}

} // namespace

bool collect_split_install_metadata(SplitInstallMetadata &metadata, const Json &installer,
    const Json &entry, const fs::path &relative, const fs::path &root, const fs::path &build) {
    const fs::path destination(installer.at("destination").get<std::string>());
    if (!relative_path(destination)) return false;
    const auto type = installer.value("type", "");
    const auto &paths = installer.at("paths");
    if (!paths.is_array() || paths.empty()) return false;
    if (relative == "." && type == "export") {
        const auto &targets = installer.at("exportTargets");
        if (metadata.export_seen || targets.size() != 1 || targets.at(0).at("id") != entry.at("id") ||
            targets.at(0).at("index") != 0 || !within("lib/cmake", destination) ||
            destination == "lib/cmake" || paths.size() != 1) return false;
        const fs::path file(paths.at(0).get<std::string>());
        if (!relative_path(file) || !within("CMakeFiles/Export", file) || file.extension() != ".cmake") return false;
        metadata.export_seen = true;
        return true;
    }
    if (relative == "." && type == "file") {
        const auto package_config = within("lib/cmake", destination) && destination != "lib/cmake";
        const auto pkg_config = destination == "lib/pkgconfig";
        if (!package_config && !pkg_config) return false;
        for (const auto &path : paths) {
            const fs::path file(path.get<std::string>());
            if (file.parent_path() != build || !regular(file) ||
                file.extension() != (package_config ? ".cmake" : ".pc") ||
                !metadata.configured_files.insert(file).second) return false;
        }
        return true;
    }
    if (relative != "." && type == "file" &&
        std::regex_match(destination.generic_string(), std::regex("share/man/man[1-9]"))) {
        std::set<fs::path> seen;
        const auto ext = "." + destination.filename().generic_string().substr(3);
        for (const auto &path : paths) {
            const fs::path item(path.get<std::string>());
            const auto file = root / item;
            if (!relative_path(item) || file.parent_path() != root / relative || !regular(file) ||
                file.extension() != ext || !seen.insert(file).second) return false;
        }
        return true;
    }
    return false;
}

} // namespace cmake2spm
