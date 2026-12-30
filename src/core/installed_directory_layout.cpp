#include "installed_directory_layout.hpp"
#include "installed_header_layout.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>

namespace cmake2spm {
namespace {

bool direct_install(const Json &directory, const Json &installer) {
    const auto &trace = directory.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(installer.at("backtrace").get<std::size_t>());
    return node.contains("command") &&
        trace.at("commands").at(node.at("command").get<std::size_t>()) == "install";
}

bool ordinary_installer(const Json &directory, const Json &installer) {
    return direct_install(directory, installer) && !installer.contains("rename") &&
        !installer.value("isOptional", false) && !installer.value("isExcludeFromAll", false);
}

// The File API identifies the directory installer but does not expose its
// pattern or exclusion filters. Corroborate the exact, simple header-only
// form emitted by CMake. Read generated metadata; never execute an install.
bool matches_directory_script(const fs::path &script, const fs::path &source) {
    if (!fs::is_regular_file(script) || script != fs::canonical(script) ||
        fs::file_size(script) > 2 * 1024 * 1024 ||
        !std::regex_match(source.generic_string(), std::regex("[A-Za-z0-9_./+ -]+"))) return false;
    const std::string expected = "file(INSTALL DESTINATION \"${CMAKE_INSTALL_PREFIX}/include\" TYPE DIRECTORY FILES \"" +
        source.generic_string() + "\" FILES_MATCHING REGEX \"/[^/]*\\\\.h$\")";
    std::ifstream stream(script);
    std::string line;
    std::size_t matches = 0;
    while (std::getline(stream, line)) {
        const auto begin = line.find_first_not_of(" \t");
        if (begin == std::string::npos) continue;
        if (line.substr(begin) == expected) ++matches;
        else if (line.find("TYPE DIRECTORY FILES") != std::string::npos) return false;
    }
    return stream.eof() && matches == 1;
}

bool exact_build_files(const fs::path &build_root, const fs::path &build_dir,
                       std::set<fs::path> generated, const std::set<fs::path> &installed_metadata) {
    static const std::set<std::string> names{
        "Makefile", "build.ninja", "CMakeCache.txt", "cmake_install.cmake", "compile_commands.json",
        ".ninja_deps", ".ninja_log", "CTestTestfile.cmake", "DartConfiguration.tcl",
        "CPackConfig.cmake", "CPackSourceConfig.cmake", "cmake2spm-configure-trace.jsonl"};
    for (const auto &item : fs::recursive_directory_iterator(build_root)) {
        const auto file = item.path();
        const auto type = item.symlink_status().type();
        if (type == fs::file_type::directory) continue;
        if (type != fs::file_type::regular) return false;
        if (generated.erase(file) || installed_metadata.count(file)) continue;
        if ((file.parent_path() == build_root || file.parent_path() == build_dir) &&
            names.count(file.filename().string())) continue;
        if (within(build_root / "CMakeFiles", file) || within(build_dir / "CMakeFiles", file) ||
            within(build_root / ".cmake", file)) {
            if (header_extension(file) || file.extension() == ".inc" || file.extension() == ".inl" ||
                file.extension() == ".ipp" || file.extension() == ".tcc") return false;
            continue;
        }
        return false;
    }
    return generated.empty();
}

} // namespace

std::optional<InstalledHeaderPlan> infer_installed_directory_layout(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &build_root) {
    try {
        const auto &directories = configuration.at("directories");
        if (directories.size() != 2) return {};
        const auto index = entry.at("directoryIndex").get<std::size_t>();
        const auto &owner_entry = directories.at(index);
        const auto &parent_entry = directories.at(owner_entry.at("parentIndex").get<std::size_t>());
        if (parent_entry.at("source") != "." || parent_entry.at("build") != "." ||
            !owner_entry.value("hasInstallRule", false) || !parent_entry.value("hasInstallRule", false))
            return {};
        const fs::path rel(owner_entry.at("source").get<std::string>());
        if (rel != rel.filename() || rel.empty() || rel == "." || rel == ".." ||
            owner_entry.at("build") != rel.generic_string() ||
            target.at("paths") != Json{{"source", rel.generic_string()}, {"build", rel.generic_string()}})
            return {};
        const auto source_dir = root / rel, build_dir = build_root / rel;
        if (source_dir != fs::canonical(source_dir) || build_dir != fs::canonical(build_dir)) return {};
        // There is no unambiguous ownership of parent-directory installers if
        // there is another concrete library or executable in the project.
        std::size_t owners = 0, owner_index = 0;
        const auto &targets = configuration.at("targets");
        for (std::size_t i = 0; i < targets.size(); ++i) {
            const auto &other = targets.at(i);
            const auto info = read_reply(reply_file(reply, other));
            if (other.at("id") == entry.at("id")) { ++owners; owner_index = i; }
            else if (info.value("type", "") != "UTILITY") return {};
        }
        if (owners != 1) return {};
        if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false) ||
            target.at("id") != entry.at("id")) return {};
        for (const auto *key : {"link", "archive", "dependencies", "linkLibraries", "interfaceLinkLibraries",
                                "compileDependencies", "interfaceCompileDependencies", "orderDependencies",
                                "fileDependencies", "objectDependencies"})
            if (populated(target, key)) return {};
        const auto &groups = target.at("compileGroups");
        if (groups.size() != 1 || groups.at(0).value("language", "") != "C") return {};
        const std::set<fs::path> roots{source_dir, build_dir, build_root};
        for (const auto &includes : {groups.at(0).at("includes"), target.at("interfaceIncludes")}) {
            std::set<fs::path> seen;
            for (const auto &include : includes) {
                const fs::path path(include.at("path").get<std::string>());
                if (!ordinary_installed_include(include) || path != fs::canonical(path) ||
                    !roots.count(path) || !seen.insert(path).second) return {};
            }
            if (seen != roots) return {};
        }
        std::set<fs::path> compiled;
        for (const auto &source : target.at("sources")) {
            const auto file = root / source.at("path").get<std::string>();
            if (file != fs::canonical(file) || !within(source_dir, file) || !fs::is_regular_file(file) ||
                source.value("isGenerated", false) || source.at("compileGroupIndex") != 0 ||
                file.extension() != ".c" || !compiled.insert(file).second) return {};
        }
        if (compiled.empty()) return {};
        const auto owner = read_reply(reply_file(reply, owner_entry));
        const auto parent = read_reply(reply_file(reply, parent_entry));
        if (owner.at("paths") != target.at("paths") || parent.at("paths") != Json{{"source", "."}, {"build", "."}})
            return {};
        const auto &artifacts = target.at("artifacts");
        const auto &destinations = target.at("install").at("destinations");
        if (artifacts.size() != 1 || destinations.size() != 1 ||
            fs::path(artifacts.at(0).at("path").get<std::string>()).extension() != ".a") return {};
        InstalledHeaderPlan plan;
        std::set<fs::path> installed_files, generated, metadata;
        std::set<std::string> destinations_seen;
        bool archive_installed = false, directory_installed = false;
        const auto add_header = [&](const fs::path &file, const fs::path &include_root,
                                    const fs::path &destination) {
            if (file != fs::canonical(file) || !fs::is_regular_file(file) || file.extension() != ".h" ||
                !within(include_root, file) || !installed_files.insert(file).second) return false;
            const auto relative = file.lexically_relative(include_root);
            if (relative != destination || !std::regex_match(relative.generic_string(), std::regex("[A-Za-z0-9_./+-]+")))
                return false;
            auto folded = relative.generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!destinations_seen.insert(folded).second) return false;
            fs::path staged_path;
            if (within(build_root, file)) {
                if (within(build_root / "CMakeFiles", file) || within(build_dir / "CMakeFiles", file) ||
                    within(build_root / ".cmake", file)) return false;
                staged_path = file.lexically_relative(build_root);
                const auto mirror = root / staged_path;
                if (mirror != fs::weakly_canonical(mirror) || exists_any(mirror) ||
                    !generated.insert(file).second) return false;
                plan.generated.push_back(staged_path.generic_string());
            } else {
                if (!within(source_dir, file)) return false;
                staged_path = file.lexically_relative(root);
            }
            plan.exported.push_back(staged_path.generic_string() + "=" + relative.generic_string());
            return true;
        };
        for (const auto &item : {owner, parent}) {
            const bool own = item.at("paths") == target.at("paths");
            for (const auto &installer : item.at("installers")) {
                const fs::path destination(installer.value("destination", ""));
                const auto type = installer.value("type", "");
                if (type == "target") {
                    if (!own || archive_installed || !direct_install(item, installer) ||
                        installer.at("targetId") != entry.at("id") || installer.at("targetIndex") != owner_index ||
                        installer.at("paths") != Json::array({artifacts.at(0).at("path")}) ||
                        installer.at("destination") != destinations.at(0).at("path")) return {};
                    archive_installed = true;
                    continue;
                }
                if (destination.empty() || destination.is_absolute() || destination != destination.lexically_normal() ||
                    std::find(destination.begin(), destination.end(), "..") != destination.end()) return {};
                if (*destination.begin() != "include") {
                    if (type == "file" && direct_install(item, installer))
                        for (const auto &path : installer.at("paths")) {
                            const auto file = root / path.get<std::string>();
                            if (within(build_root, file) && file == fs::canonical(file) && fs::is_regular_file(file) &&
                                (file.extension() == ".cmake" || file.extension() == ".pc")) metadata.insert(file);
                        }
                    continue;
                }
                if (!ordinary_installer(item, installer)) return {};
                if (type == "directory") {
                    if (!own || directory_installed || destination != "include" || installer.at("paths").size() != 1)
                        return {};
                    const auto dir = root / installer.at("paths").at(0).get<std::string>();
                    if (dir != fs::canonical(dir) || dir.parent_path() != source_dir || !fs::is_directory(dir) ||
                        !matches_directory_script(build_dir / "cmake_install.cmake", dir)) return {};
                    directory_installed = true;
                    std::size_t header_count = 0;
                    for (const auto &file : fs::recursive_directory_iterator(dir)) {
                        const auto file_type = file.symlink_status().type();
                        if (file_type == fs::file_type::directory) continue;
                        if (file_type != fs::file_type::regular) return {};
                        if (file.path().extension() != ".h") continue;
                        if (!add_header(file.path(), source_dir, file.path().lexically_relative(source_dir))) return {};
                        ++header_count;
                    }
                    if (header_count == 0) return {};
                } else if (type == "file") {
                    for (const auto &path : installer.at("paths")) {
                        const auto file = root / path.get<std::string>();
                        const auto relative = destination.lexically_relative("include") / file.filename();
                        if (!own && !within(build_root, file)) return {};
                        if (!own && within(build_dir, file)) return {};
                        const auto &include_root = within(build_dir, file) ? build_dir :
                            within(build_root, file) ? build_root : source_dir;
                        if (!add_header(file, include_root, relative.lexically_normal())) return {};
                    }
                } else return {};
            }
        }
        if (!archive_installed || !directory_installed || generated.empty() ||
            !exact_build_files(build_root, build_dir, generated, metadata)) return {};
        std::sort(plan.generated.begin(), plan.generated.end());
        std::sort(plan.exported.begin(), plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
