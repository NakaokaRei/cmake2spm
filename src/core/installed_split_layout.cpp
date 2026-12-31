#include "installed_split_layout.hpp"
#include "installed_header_layout.hpp"
#include "installed_split_metadata.hpp"
#include "installed_source_list.hpp"
#include "installed_threads_probe.hpp"
#include "native_zlib.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <regex>

namespace cmake2spm {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool regular(const fs::path &path) {
    return fs::is_regular_file(path) && path == fs::canonical(path);
}

bool portable(const fs::path &path) {
    return std::regex_match(path.filename().generic_string(), std::regex("[A-Za-z0-9_.+-]+"));
}

bool custom_configuration(const std::string &key) {
    static const std::set<std::string> keys{
        "CMAKE_MODULE_PATH", "CMAKE_PREFIX_PATH", "CMAKE_TOOLCHAIN_FILE",
        "CMAKE_USER_MAKE_RULES_OVERRIDE", "CMAKE_USER_MAKE_RULES_OVERRIDE_C"};
    return keys.count(key) || (key.rfind("CMAKE_PROJECT_", 0) == 0 && key.find("_INCLUDE") != std::string::npos);
}

bool cache_is_local(const fs::path &build, const std::optional<fs::path> &hook) {
    const auto cache = build / "CMakeCache.txt";
    if (!regular(cache) || fs::file_size(cache) > 2 * 1024 * 1024) return false;
    std::ifstream stream(cache);
    std::string line;
    while (std::getline(stream, line)) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon == std::string::npos || equals == std::string::npos || colon > equals) continue;
        const auto key = line.substr(0, colon);
        if (custom_configuration(key) && equals + 1 != line.size() &&
            !(hook && key == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES" && line.substr(equals + 1) == hook->string()))
            return false;
    }
    return stream.eof();
}

bool direct_install(const Json &directory, const Json &entry, const fs::path &script) {
    const auto &trace = directory.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(entry.at("backtrace").get<std::size_t>());
    return node.contains("command") &&
        lower(trace.at("commands").at(node.at("command").get<std::size_t>()).get<std::string>()) == "install" &&
        fs::path(trace.at("files").at(node.at("file").get<std::size_t>()).get<std::string>()) == script &&
        node.contains("line");
}

struct ConfiguredSplitInputs {
    std::map<fs::path, fs::path> headers;
    std::set<fs::path> metadata;
};

std::optional<ConfiguredSplitInputs> configured_headers(
    const fs::path &root, const fs::path &build,
    const std::map<fs::path, std::size_t> &directories, const fs::path &public_dir,
    const fs::path &target_dir, const std::optional<fs::path> &hook,
    const SplitInstallMetadata &metadata, const std::set<fs::path> &sources, bool unused_threads) {
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    if (!regular(trace) || fs::file_size(trace) > 16 * 1024 * 1024 || !cache_is_local(build, hook)) return {};
    std::ifstream stream(trace);
    std::string line;
    if (!std::getline(stream, line) || Json::parse(line).at("version").at("major") != 1) return {};
    std::set<fs::path> seen, children;
    ConfiguredSplitInputs outputs;
    bool package_helpers = false, cpack = false, threads_seen = false;
    std::optional<fs::path> source_list;
    bool source_list_included = false;
    // No external modules, generators or writes in this bounded layout.
    static const std::set<std::string> commands{
        "cmake_minimum_required","project","add_subdirectory","add_library",
        "set","option","if","else","elseif","endif","target_include_directories",
        "target_compile_definitions","target_compile_options","set_target_properties",
        "install","configure_file","include","configure_package_config_file","write_basic_package_version_file","file","find_package"};
    while (std::getline(stream, line)) {
        const auto entry = Json::parse(line);
        const fs::path file(entry.value("file", ""));
        if (!within(root, file) || file.filename() != "CMakeLists.txt" || !regular(file)) return {};
        const auto relative = file.parent_path().lexically_relative(root);
        const auto known = directories.find(relative);
        if (known == directories.end() || entry.value("frame", 0) != 1 ||
            entry.value("global_frame", 0) != known->second + 1) return {};
        seen.insert(relative);
        const auto command = lower(entry.at("cmd").get<std::string>());
        const auto &args = entry.at("args");
        if (!commands.count(command)) return {};
        if (command == "set" && !args.empty() && custom_configuration(args.at(0).get<std::string>())) return {};
        if (command == "add_subdirectory") {
            if (args.size() != 1) return {};
            const fs::path name(args.at(0).get<std::string>());
            if (name != name.filename() || name == "." || name == ".." || name.empty()) return {};
            const auto child = (relative / name).lexically_normal();
            if (!directories.count(child) || !children.insert(child).second) return {};
        } else if (command == "find_package") {
            if (!unused_threads || threads_seen || relative != "." ||
                (args != Json::array({"Threads"}) && args != Json::array({"Threads","REQUIRED"}))) return {};
            threads_seen = true;
        } else if (command == "file") {
            if (relative != target_dir || args.size() != 3 || args.at(0) != "WRITE" || source_list) return {};
            const fs::path output(args.at(1).get<std::string>());
            if (output.parent_path() != build / target_dir ||
                !verify_generated_source_list(output, args.at(2).get<std::string>(), root / target_dir, sources)) return {};
            source_list = output;
        } else if (command == "include") {
            if (args.size() != 1) return {};
            if (relative == target_dir) {
                if (!source_list || source_list_included || args.at(0) != source_list->generic_string()) return {};
                source_list_included = true;
                continue;
            }
            if (relative != ".") return {};
            if (args.at(0) == "CMakePackageConfigHelpers") {
                if (package_helpers) return {};
                package_helpers = true;
            } else if (args.at(0) == "CPack") {
                if (cpack) return {};
                cpack = true;
            } else return {};
        } else if (command == "configure_package_config_file" || command == "write_basic_package_version_file") {
            if (relative != "." || !package_helpers || args.empty()) return {};
            const std::size_t index = command == "configure_package_config_file" ? 1 : 0;
            if (args.size() <= index) return {};
            if (index == 1) {
                const auto input = root / args.at(0).get<std::string>();
                if (!regular(input) || !within(root, input)) return {};
            }
            const auto output = build / args.at(index).get<std::string>();
            if (!metadata.configured_files.count(output) || output.extension() != ".cmake" ||
                !regular(output) || !outputs.metadata.insert(output).second) return {};
        } else if (command == "configure_file") {
            if (relative == ".") {
                if (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY")) return {};
                const auto input = root / args.at(0).get<std::string>();
                const auto output = build / args.at(1).get<std::string>();
                if (!regular(input) || input.parent_path() != root || !regular(output) ||
                    !metadata.configured_files.count(output) || !outputs.metadata.insert(output).second) return {};
                continue;
            }
            if (relative != public_dir && relative != target_dir) return {};
            if (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY")) return {};
            const auto input = file.parent_path() / args.at(0).get<std::string>();
            const fs::path output(args.at(1).get<std::string>());
            if (!regular(input) || !regular(output) || input.parent_path() != file.parent_path() ||
                !portable(input) || input.extension() != ".in" || input.stem() != output.filename() ||
                output.parent_path() != build || output.extension() != ".h" ||
                !outputs.headers.emplace(output, relative).second) return {};
        }
    }
    if (!stream.eof() || seen.size() != directories.size() || children.size() + 1 != directories.size() ||
        outputs.headers.size() < 2 || outputs.metadata != metadata.configured_files || threads_seen != unused_threads) return {};
    if (source_list) {
        if (!source_list_included || !outputs.metadata.insert(*source_list).second) return {};
    }
    if (cpack)
        for (const auto *name : {"CPackConfig.cmake", "CPackSourceConfig.cmake"}) {
            const auto path = build / name;
            if (!regular(path) || !outputs.metadata.insert(path).second) return {};
        }
    return outputs;
}

bool exact_build_tree(const fs::path &build, const std::map<fs::path, std::size_t> &directories,
                      std::set<fs::path> expected, const std::optional<fs::path> &hook) {
    static const std::set<std::string> known{
        "Makefile","build.ninja","CMakeCache.txt","cmake_install.cmake",
        "compile_commands.json",".ninja_deps",".ninja_log","cmake2spm-configure-trace.jsonl"};
    for (const auto &item : fs::recursive_directory_iterator(build)) {
        const auto path = item.path();
        if (item.symlink_status().type() == fs::file_type::directory) continue;
        if (item.symlink_status().type() != fs::file_type::regular) return false;
        if (expected.erase(path) || (hook && path == *hook)) continue;
        if (directories.count(path.parent_path().lexically_relative(build)) && known.count(path.filename().string())) continue;
        bool internal = within(build / ".cmake", path);
        for (const auto &[dir, depth] : directories)
            if (within((build / dir / "CMakeFiles").lexically_normal(), path)) internal = true;
        if (!internal || header_extension(path) || path.extension() == ".inc" ||
            path.extension() == ".inl" || path.extension() == ".ipp" || path.extension() == ".tcc") return false;
    }
    return expected.empty();
}

} // namespace

std::optional<InstalledHeaderPlan> infer_split_installed_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &build, bool native_zlib_probe) {
    try {
        if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false) ||
            target.at("id") != entry.at("id") || configuration.at("targets").size() != 1 ||
            configuration.at("targets").at(0).at("id") != entry.at("id")) return {};
        for (const auto *key : {"link", "archive", "linkLibraries", "interfaceLinkLibraries", "dependencies",
                               "orderDependencies", "compileDependencies", "interfaceCompileDependencies",
                               "fileDependencies", "objectDependencies"})
            if (populated(target, key)) return {};
        const auto &groups = target.at("compileGroups");
        if (groups.size() != 1 || groups.at(0).value("language", "") != "C") return {};
        const fs::path target_dir(target.at("paths").at("source").get<std::string>());
        if (target_dir == "." || target_dir.parent_path().empty() || target_dir != target_dir.lexically_normal() ||
            target.at("paths").at("build") != target_dir.generic_string()) return {};
        const auto &all_dirs = configuration.at("directories");
        if (all_dirs.size() < 4 || all_dirs.size() > 8) return {};
        const bool unused_threads = verify_unused_threads_probe(configuration, target, reply, root, build);
        if (populated(configuration, "abstractTargets") && !unused_threads) return {};
        std::map<fs::path, std::size_t> directories;
        std::optional<fs::path> public_dir;
        const auto &interface_includes = target.at("interfaceIncludes");
        if (interface_includes.size() != 3) return {};
        std::set<fs::path> public_roots{root, build};
        for (const auto &include : interface_includes) {
            const fs::path path(include.at("path").get<std::string>());
            if (!ordinary_installed_include(include) || path != fs::canonical(path) || !fs::is_directory(path)) return {};
            if (path == root || path == build) continue;
            if (public_dir || path.parent_path() != root) return {};
            public_dir = path.lexically_relative(root);
            public_roots.insert(path);
        }
        if (!public_dir || public_roots.size() != 3 || *public_dir == target_dir) return {};
        for (const auto &include : {interface_includes, groups.at(0).at("includes")}) {
            std::set<fs::path> seen;
            for (const auto &item : include) {
                const fs::path path(item.at("path").get<std::string>());
                if (!ordinary_installed_include(item) || path != fs::canonical(path) ||
                    !fs::is_directory(path) || !seen.insert(path).second ||
                    (!public_roots.count(path) && !within(root / target_dir, path))) return {};
            }
            for (const auto &path : public_roots) if (!seen.count(path)) return {};
        }
        std::optional<Json> headers;
        SplitInstallMetadata metadata;
        bool installed_library = false;
        const auto &artifact = target.at("artifacts");
        const auto &dest = target.at("install").at("destinations");
        if (artifact.size() != 1 || dest.size() != 1 ||
            fs::path(artifact.at(0).at("path").get<std::string>()).extension() != ".a") return {};
        for (std::size_t i = 0; i < all_dirs.size(); ++i) {
            const auto &dir = all_dirs.at(i);
            const fs::path relative(dir.at("source").get<std::string>());
            if (relative.empty() || relative.is_absolute() || relative != relative.lexically_normal() ||
                std::find(relative.begin(), relative.end(), "..") != relative.end() ||
                dir.at("build") != relative.generic_string() ||
                dir.at("projectIndex") != entry.at("projectIndex") ||
                !regular((root / relative / "CMakeLists.txt").lexically_normal())) return {};
            const auto depth = relative == "." ? 0 : static_cast<std::size_t>(std::distance(relative.begin(), relative.end()));
            if (depth > 2 || !directories.emplace(relative, depth).second) return {};
            if (depth == 0) {
                if (dir.contains("parentIndex")) return {};
            } else {
                if (!dir.contains("parentIndex")) return {};
                const auto parent = relative.parent_path().empty() ? fs::path(".") : relative.parent_path();
                if (all_dirs.at(dir.at("parentIndex").get<std::size_t>()).at("source") != parent.generic_string()) return {};
            }
            if (relative == target_dir) {
                if (entry.at("directoryIndex") != i || dir.at("targetIndexes") != Json::array({0})) return {};
            } else if (populated(dir, "targetIndexes")) return {};
            if (populated(dir, "abstractTargetIndexes") && !(unused_threads && relative == "." &&
                dir.at("abstractTargetIndexes") == Json::array({0}))) return {};
            const auto details = read_reply(reply_file(reply, dir));
            if (details.at("paths") != Json{{"source",relative.generic_string()},{"build",relative.generic_string()}}) return {};
            for (const auto &installer : details.at("installers")) {
                if (!direct_install(details, installer, (relative / "CMakeLists.txt").lexically_normal()) ||
                    installer.value("isOptional", false) || installer.value("isExcludeFromAll", false) ||
                    installer.contains("rename")) return {};
                if (relative == target_dir && installer.value("type", "") == "target" &&
                    installer.at("targetId") == entry.at("id") && installer.at("targetIndex") == 0 &&
                    installer.at("paths") == Json::array({artifact.at(0).at("path")}) &&
                    installer.at("destination") == dest.at(0).at("path") && installer.at("destination") == "lib") {
                    if (installed_library) return {};
                    installed_library = true;
                } else if (relative == *public_dir && installer.at("type") == "file" && installer.at("destination") == "include") {
                    if (headers) return {};
                    headers = installer.at("paths");
                } else if (!collect_split_install_metadata(metadata, installer, entry, relative, root, build)) return {};
            }
        }
        if (!installed_library || !headers || headers->empty() || !directories.count(".")) return {};
        std::set<fs::path> sources;
        for (const auto &source : target.at("sources")) {
            const auto file = root / source.at("path").get<std::string>();
            if (!regular(file) || source.value("isGenerated", false) || !source.contains("compileGroupIndex") ||
                source.at("compileGroupIndex") != 0 || file.extension() != ".c" ||
                !within(root / target_dir, file) || !sources.insert(file).second) return {};
        }
        if (sources.empty()) return {};
        const auto hook = native_zlib_probe ? inert_native_zlib_probe_metadata(build) : std::optional<fs::path>{};
        const auto configured = configured_headers(root, build, directories, *public_dir, target_dir, hook, metadata, sources, unused_threads);
        if (!configured) return {};
        auto generated_files = configured->metadata;
        for (const auto &[path, directory] : configured->headers) generated_files.insert(path);
        if (!exact_build_tree(build, directories, generated_files, hook)) return {};
        InstalledHeaderPlan plan;
        std::set<std::string> names;
        std::set<fs::path> public_generated;
        for (const auto &value : *headers) {
            const auto file = root / value.get<std::string>();
            if (!regular(file) || file.extension() != ".h" || !portable(file) ||
                !names.insert(lower(file.filename().generic_string())).second) return {};
            if (configured->headers.count(file)) {
                if (configured->headers.at(file) != *public_dir) return {};
                public_generated.insert(file);
                plan.exported.push_back(file.lexically_relative(build).generic_string());
            } else if (file.parent_path() == root / *public_dir) {
                plan.exported.push_back(file.lexically_relative(root).generic_string());
            } else return {};
        }
        if (public_generated.empty() || public_generated.size() == configured->headers.size() ||
            plan.exported.size() == public_generated.size()) return {};
        for (const auto &[path, directory] : configured->headers) {
            if (directory != (public_generated.count(path) ? *public_dir : target_dir)) return {};
            const auto relative = path.lexically_relative(build);
            if (exists_any(root / relative) || root / relative != fs::weakly_canonical(root / relative)) return {};
            plan.generated.push_back(relative.generic_string());
        }
        std::sort(plan.generated.begin(), plan.generated.end());
        std::sort(plan.exported.begin(), plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
