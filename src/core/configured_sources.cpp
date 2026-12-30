#include "configured_sources.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {

std::optional<ConfiguredSourcePlan> infer_configured_source_layout(
    const Json &target, const fs::path &root, const fs::path &build_root) {
    try {
        if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false) ||
            target.at("paths").value("source", "") != "." || target.at("paths").value("build", "") != ".")
            return {};
        for (const auto *key : {"link", "archive", "dependencies", "orderDependencies", "linkLibraries",
                               "interfaceLinkLibraries", "compileDependencies", "interfaceCompileDependencies",
                               "fileDependencies", "objectDependencies"})
            if (populated(target, key)) return {};
        const auto &groups = target.at("compileGroups");
        const auto &public_includes = target.at("interfaceIncludes");
        if (groups.size() != 1 || public_includes.size() != 1) return {};
        const auto &group = groups.at(0);
        const auto language = group.value("language", "");
        if (language != "C" && language != "CXX") return {};
        const bool cxx = language == "CXX";
        const auto &includes = group.at("includes");
        if (includes.size() != 1) return {};
        const auto ordinary = [](const Json &include) {
            return !include.value("isSystem", false) && !include.contains("languages");
        };
        const auto &include = includes.at(0);
        const fs::path directory(include.at("path").get<std::string>());
        if (!ordinary(include) || !ordinary(public_includes.at(0)) ||
            fs::path(public_includes.at(0).at("path").get<std::string>()) != directory ||
            !directory.is_absolute() || directory != fs::canonical(directory) || directory == build_root ||
            !within(build_root, directory) || !fs::is_directory(directory) || !include.contains("backtrace"))
            return {};
        const auto &backtrace = target.at("backtraceGraph");
        const auto &site = backtrace.at("nodes").at(include.at("backtrace").get<std::size_t>());
        if (!site.contains("command") ||
            backtrace.at("commands").at(site.at("command").get<std::size_t>()) != "target_include_directories")
            return {};
        const auto relative_directory = directory.lexically_relative(build_root);
        const auto destination = root / relative_directory;
        if (!std::regex_match(relative_directory.generic_string(), std::regex("[A-Za-z0-9_./+-]+")) ||
            exists_any(destination) || destination != fs::weakly_canonical(destination))
            return {};
        std::set<fs::path> approved;
        std::set<std::string> portable_names;
        std::set<std::size_t> compiled, reported;
        ConfiguredSourcePlan result;
        const auto &sources = target.at("sources");
        for (std::size_t i = 0; i < sources.size(); ++i) {
            const auto &entry = sources.at(i);
            const fs::path file(entry.at("path").get<std::string>());
            // Exclude CMake build-rule outputs, whose contents can change
            // during the subsequent native build even if a placeholder exists.
            if (entry.value("isGenerated", false) || !file.is_absolute() || file.parent_path() != directory ||
                file != fs::canonical(file) || !fs::is_regular_file(file) || !approved.insert(file).second)
                return {};
            auto name = file.filename().generic_string();
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!portable_names.insert(name).second) return {};
            const auto relative = file.lexically_relative(build_root).generic_string();
            if (entry.contains("compileGroupIndex")) {
                const auto extension = file.extension();
                if (entry.at("compileGroupIndex") != 0 ||
                    (cxx ? extension != ".cc" && extension != ".cpp" && extension != ".cxx" : extension != ".c"))
                    return {};
                compiled.insert(i);
                result.sources.push_back(relative);
            } else {
                if (cxx ? !header_extension(file) : file.extension() != ".h") return {};
                result.headers.push_back(relative);
            }
        }
        for (const auto &i : group.at("sourceIndexes"))
            if (!reported.insert(i.get<std::size_t>()).second) return {};
        if (compiled.empty() || compiled != reported || result.headers.empty()) return {};
        for (const auto &entry : fs::directory_iterator(directory))
            if (entry.symlink_status().type() != fs::file_type::regular || !approved.erase(entry.path()))
                return {};
        if (!approved.empty()) return {};
        std::sort(result.headers.begin(), result.headers.end());
        std::sort(result.sources.begin(), result.sources.end());
        return result;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
