#include "localized_exclusions.hpp"
#include "files.hpp"

namespace cmake2spm {

bool protect_localization_inputs(TargetExclusions &exclusions, const Json &configuration,
    const Json &target, const fs::path &reply, const fs::path &root, const fs::path &cmake_root) {
    try {
        const auto protect = [&](const std::string &path) {
            const auto full = fs::weakly_canonical(cmake_root / path);
            if (within(root, full)) exclusions.protect(full, "CMake resource or source input");
        };
        for (const auto &source : target.at("sources"))
            protect(source.at("path").get<std::string>());
        for (const auto &directory : configuration.at("directories")) {
            if (!directory.value("hasInstallRule", false)) continue;
            const auto record = read_reply(reply_file(reply, directory));
            for (const auto &installer : record.at("installers")) {
                const auto type = installer.value("type", "");
                if (type == "target" || type == "export") continue;
                if (type != "file" && type != "directory" && type != "fileSet") return false;
                const auto &paths = installer.at("paths");
                if (!paths.is_array() || paths.empty()) return false;
                for (const auto &path : paths) {
                    if (type == "fileSet") protect(path.at("from").get<std::string>());
                    else protect(path.get<std::string>());
                }
            }
        }
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace cmake2spm
