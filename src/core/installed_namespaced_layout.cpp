#include "installed_namespaced_layout.hpp"
#include "installed_header_layout.hpp"
#include "installed_split_metadata.hpp"
#include "native_zlib.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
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
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
bool portable(const fs::path &path) {
    return std::regex_match(path.generic_string(), std::regex("[A-Za-z0-9_.+-]+"));
}
bool protected_key(const std::string &key) {
    static const std::set<std::string> keys{"CMAKE_MODULE_PATH","CMAKE_PREFIX_PATH","CMAKE_TOOLCHAIN_FILE",
        "CMAKE_USER_MAKE_RULES_OVERRIDE","CMAKE_USER_MAKE_RULES_OVERRIDE_C","CMAKE_FIND_ROOT_PATH",
        "CMAKE_FIND_PACKAGE_PREFER_CONFIG"};
    return keys.count(key) || (key.rfind("CMAKE_PROJECT_",0) == 0 && key.find("_INCLUDE") != std::string::npos);
}
bool local_cache(const fs::path &build, const std::optional<fs::path> &hook) {
    const auto cache = build / "CMakeCache.txt";
    if (!regular(cache) || fs::file_size(cache) > 2 * 1024 * 1024) return false;
    std::ifstream stream(cache);
    std::string line;
    while (std::getline(stream,line)) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon == std::string::npos || equals == std::string::npos || colon > equals) continue;
        const auto key = line.substr(0,colon);
        if (protected_key(key) && equals + 1 != line.size() &&
            !(hook && key == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES" && line.substr(equals+1) == hook->generic_string()))
            return false;
    }
    return stream.eof();
}

bool direct_install(const Json &directory, const Json &installer) {
    const auto &trace = directory.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(installer.at("backtrace").get<std::size_t>());
    return node.contains("line") && node.contains("command") &&
        lower(trace.at("commands").at(node.at("command").get<std::size_t>()).get<std::string>()) == "install" &&
        trace.at("files").at(node.at("file").get<std::size_t>()) == "CMakeLists.txt" &&
        !installer.value("isOptional", false) && !installer.value("isExcludeFromAll", false) &&
        !installer.contains("rename");
}

struct RootMetadata {
    SplitInstallMetadata packaging;
    std::set<fs::path> programs;
};

std::optional<RootMetadata> metadata_for(const Json &directory, const Json &entry,
    const fs::path &header_destination, const fs::path &root, const fs::path &build) {
    RootMetadata result;
    for (const auto &installer : directory.at("installers")) {
        if (!direct_install(directory, installer)) return {};
        const auto type = installer.value("type", "");
        const fs::path dest(installer.at("destination").get<std::string>());
        if (!relative_path(dest)) return {};
        if (dest == header_destination) {
            if (type != "file") return {};
            continue; // exact header membership validated independently
        }
        if (type == "target") {
            if (installer.at("targetId") != entry.at("id") || installer.at("targetIndex") != 0) return {};
            continue; // artifact and destination validated independently
        }
        if (type == "file" && dest == "bin") {
            for (const auto &path : installer.at("paths")) {
                const fs::path file(path.get<std::string>());
                if (file.parent_path() != build || !regular(file) || !portable(file.filename()) ||
                    file.has_extension() || !result.programs.insert(file).second) return {};
            }
        } else if (within("share/man", dest) && type == "file" &&
                   std::regex_match(dest.generic_string(),std::regex("share/man/man[1-9]"))) {
            for (const auto &path : installer.at("paths")) {
                const fs::path relative(path.get<std::string>()), file = root / relative;
                if (!relative_path(relative) || relative.parent_path().parent_path() != fs::path() ||
                    !regular(file) || relative.parent_path().empty() ||
                    file.extension() != "." + dest.filename().generic_string().substr(3)) return {};
            }
        } else if (type == "directory" && within("share/doc", dest)) {
            for (const auto &path : installer.at("paths")) {
                const fs::path relative(path.at("from").get<std::string>()), dir = root / relative;
                if (!relative_path(relative) || relative != relative.filename() || dir == root ||
                    !fs::is_directory(dir) || dir != fs::canonical(dir) || relative == "include" ||
                    path.at("to") != ".") return {};
            }
        } else if (!collect_split_install_metadata(result.packaging, installer, entry, ".", root, build)) return {};
    }
    return result;
}

std::optional<std::set<fs::path>> verify_trace(
    const fs::path &root, const fs::path &build, const fs::path &namespace_path,
    const std::set<fs::path> &public_generated, const RootMetadata &metadata,
    const std::optional<fs::path> &hook, const std::string &target_name, bool native_math, bool native_threads) {
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    if (!regular(trace) || fs::file_size(trace) > 16 * 1024 * 1024 || !local_cache(build, hook)) return {};
    std::ifstream stream(trace);
    std::string line;
    if (!std::getline(stream,line) || Json::parse(line).at("version").at("major") != 1) return {};
    const auto script = root / "CMakeLists.txt";
    std::set<fs::path> generated, staged_headers, public_seen, program_installs;
    auto expected_metadata = metadata.packaging.configured_files;
    expected_metadata.insert(metadata.programs.begin(), metadata.programs.end());
    bool package_helpers = false, cpack = false, math_seen = false, threads_seen = false,
         threads_link_seen = false, required_threads_seen = false;
    static const std::set<std::string> commands{
        "cmake_minimum_required","project","option","set","if","else","elseif","endif",
        "foreach","endforeach","list","math","string","cmake_dependent_option","check_symbol_exists",
        "check_c_source_compiles","check_include_files","add_library","target_include_directories",
        "target_link_libraries","set_target_properties","install","configure_file",
        "include","file","configure_package_config_file","write_basic_package_version_file","find_package"};
    static const std::set<std::string> modules{
        "CheckCSourceCompiles","CheckFunctionExists","CheckIncludeFiles","CheckLibraryExists",
        "CheckStructHasMember","CheckSymbolExists","CMakeDependentOption","CMakePackageConfigHelpers",
        "FindPkgConfig","GNUInstallDirs","CPack"};
    while (std::getline(stream,line)) {
        const auto entry = Json::parse(line);
        if (entry.at("file") != script.generic_string() || entry.value("frame",0) != 1 ||
            entry.value("global_frame",0) != 1) return {};
        const auto command = lower(entry.at("cmd").get<std::string>());
        const auto &args = entry.at("args");
        if (!commands.count(command)) return {};
        for (const auto &arg : args)
            if (arg.is_string() && (protected_key(arg.get<std::string>()) || arg == "CMAKE_ROOT" ||
                                    arg == "CMAKE_FIND_PACKAGE_REDIRECTS_DIR" ||
                                    (native_threads && arg == "CMAKE_REQUIRED_LIBRARIES" && command != "list") ||
                                    (native_threads && arg == "Threads::Threads" &&
                                     command != "list" && command != "target_link_libraries"))) return {};
        if (command == "include") {
            if (args.size() != 1 || !modules.count(args.at(0).get<std::string>())) return {};
            if (args.at(0) == "CMakePackageConfigHelpers") { if (package_helpers) return {}; package_helpers = true; }
            if (args.at(0) == "CPack") { if (cpack) return {}; cpack = true; }
        } else if (command == "file") {
            if (args.size() == 3 && args.at(0) == "READ") {
                const auto path = root / args.at(1).get<std::string>();
                if (!regular(path) || path.parent_path() != root || fs::file_size(path) > 1024 * 1024) return {};
            } else if (args.size() == 4 && args.at(0) == "RELATIVE_PATH") {
                if (!fs::path(args.at(2).get<std::string>()).is_absolute() ||
                    !fs::path(args.at(3).get<std::string>()).is_absolute()) return {};
            } else return {};
        } else if (command == "find_package") {
            if (!native_threads || threads_seen || args != Json::array({"Threads","REQUIRED"})) return {};
            threads_seen = true;
        } else if (command == "list" && args.size() >= 2 && args.at(1) == "CMAKE_REQUIRED_LIBRARIES" &&
                   native_threads) {
            if (!threads_seen || required_threads_seen ||
                args != Json::array({"APPEND","CMAKE_REQUIRED_LIBRARIES","Threads::Threads"})) return {};
            required_threads_seen = true;
        } else if (command == "target_link_libraries") {
            if (args.size() != 3 || args.at(0) != target_name ||
                (args.at(1) != "PRIVATE" && args.at(1) != "PUBLIC")) return {};
            if (args.at(2) == "m" && native_math && !math_seen) math_seen = true;
            else if (args.at(2) == "Threads::Threads" && native_threads && threads_seen && !threads_link_seen)
                threads_link_seen = true;
            else return {};
        } else if (command == "configure_package_config_file" || command == "write_basic_package_version_file") {
            if (!package_helpers || args.empty()) return {};
            const std::size_t index = command == "configure_package_config_file" ? 1 : 0;
            if (args.size() <= index) return {};
            if (index == 1) {
                const auto input = root / args.at(0).get<std::string>();
                if (!regular(input) || input.parent_path() != root) return {};
            }
            const auto output = build / args.at(index).get<std::string>();
            if (!metadata.packaging.configured_files.count(output) || output.extension() != ".cmake" ||
                !regular(output) || !generated.insert(output).second) return {};
        } else if (command == "configure_file") {
            if (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY")) return {};
            const auto input = root / args.at(0).get<std::string>(), output = build / args.at(1).get<std::string>();
            if (!regular(input) || !regular(output) || !within(root,input) || !within(build,output) ||
                input.extension() != ".in" || !generated.insert(output).second) return {};
            if (expected_metadata.count(output)) {
                if (input.parent_path() != root) return {};
                continue;
            }
            if (output.extension() != ".h") return {};
            auto basename = input.stem();
            if (basename.extension() == ".cmake") basename = basename.stem();
            if (basename != output.filename()) return {};
            if (public_generated.count(output)) {
                if (input.parent_path() != root / "include" / namespace_path ||
                    output.parent_path() != build / namespace_path || !public_seen.insert(output).second) return {};
            } else if (input.parent_path() != root || output.parent_path() != build) return {};
            staged_headers.insert(output);
        } else if (command == "install" && !args.empty() && args.at(0) == "PROGRAMS") {
            if (args.size() < 4 || args.at(2) != "DESTINATION" || args.at(3) != "bin") return {};
            const fs::path file(args.at(1).get<std::string>());
            if (!metadata.programs.count(file) || !program_installs.insert(file).second) return {};
        }
    }
    if (!stream.eof() || public_seen != public_generated || staged_headers.size() <= public_generated.size() ||
        program_installs != metadata.programs || math_seen != native_math ||
        threads_seen != native_threads || threads_link_seen != native_threads) return {};
    auto expected = expected_metadata;
    expected.insert(staged_headers.begin(), staged_headers.end());
    if (generated != expected) return {};
    if (cpack)
        for (const auto *name : {"CPackConfig.cmake","CPackSourceConfig.cmake"}) {
            const auto output = build / name;
            if (!regular(output) || !generated.insert(output).second) return {};
        }
    if (hook) generated.insert(*hook);
    static const std::set<std::string> known{"CMakeCache.txt","build.ninja","Makefile","cmake_install.cmake",
        "compile_commands.json",".ninja_deps",".ninja_log","cmake2spm-configure-trace.jsonl"};
    for (const auto &item : fs::recursive_directory_iterator(build)) {
        const auto path = item.path();
        if (item.symlink_status().type() == fs::file_type::directory) continue;
        if (!regular(path)) return {};
        if (generated.erase(path)) continue;
        if (path.parent_path() == build && known.count(path.filename().string())) continue;
        if ((!within(build / "CMakeFiles",path) && !within(build / ".cmake",path)) ||
            header_extension(path) || path.extension() == ".inc" || path.extension() == ".inl" ||
            path.extension() == ".ipp" || path.extension() == ".tcc") return {};
    }
    if (!generated.empty()) return {};
    return staged_headers;
}

} // namespace

std::optional<InstalledHeaderPlan> infer_namespaced_installed_headers(
    const Json &configuration, const Json &entry, const Json &target, const Json &directory,
    const Json &headers, const fs::path &header_destination, const fs::path &root,
    const fs::path &build, bool native_zlib_probe, bool native_threads) {
    try {
        const auto abstract = configuration.value("abstractTargets", Json::array());
        if (configuration.at("directories").size() != 1 || configuration.at("targets").size() != 1 ||
            (native_threads ? abstract.size() != 1 || abstract.at(0).value("name","") != "Threads::Threads"
                            : !abstract.empty()) || configuration.at("targets").at(0).at("id") != entry.at("id") ||
            target.at("paths") != Json{{"source","."},{"build","."}} ||
            target.at("compileGroups").size() != 1 || target.at("compileGroups").at(0).at("language") != "C") return {};
        const auto include_root = root / "include";
        const auto namespace_path = header_destination.filename();
        if (namespace_path.empty() || !portable(namespace_path) || !within("include",header_destination) ||
            header_destination == "include" || std::distance(header_destination.begin(),header_destination.end()) > 3 ||
            !fs::is_directory(include_root / namespace_path)) return {};
        const std::set<fs::path> roots{include_root,build};
        for (const auto &includes : {target.at("interfaceIncludes"),target.at("compileGroups").at(0).at("includes")}) {
            std::set<fs::path> seen;
            for (const auto &item : includes) {
                const fs::path path(item.at("path").get<std::string>());
                if (!ordinary_installed_include(item) || path != fs::canonical(path) ||
                    !roots.count(path) || !seen.insert(path).second) return {};
            }
            if (seen != roots) return {};
        }
        std::set<fs::path> listed_headers, compiled, source_headers, public_generated;
        for (const auto &source : target.at("sources")) {
            const auto file = root / source.at("path").get<std::string>();
            if (!regular(file) || source.value("isGenerated",false)) return {};
            if (source.contains("compileGroupIndex")) {
                if (source.at("compileGroupIndex") != 0 || file.extension() != ".c" ||
                    file.parent_path() != root || !compiled.insert(file).second) return {};
            } else if (file.parent_path() != include_root / namespace_path || file.extension() != ".h" ||
                       !listed_headers.insert(file).second) return {};
        }
        if (compiled.empty() || listed_headers.empty()) return {};
        InstalledHeaderPlan plan;
        std::set<std::string> names;
        for (const auto &value : headers) {
            const auto file = root / value.get<std::string>();
            if (!regular(file) || file.extension() != ".h" || !portable(file.filename()) ||
                !names.insert(lower(file.filename().generic_string())).second) return {};
            const auto destination = namespace_path / file.filename();
            if (file.parent_path() == include_root / namespace_path) {
                if (!source_headers.insert(file).second) return {};
                plan.exported.push_back(file.lexically_relative(root).generic_string() + "=" + destination.generic_string());
            } else if (file.parent_path() == build / namespace_path) {
                if (!public_generated.insert(file).second) return {};
                plan.exported.push_back(file.lexically_relative(build).generic_string() + "=" + destination.generic_string());
            } else return {};
        }
        if (source_headers != listed_headers || public_generated.empty()) return {};
        const auto metadata = metadata_for(directory,entry,header_destination,root,build);
        if (!metadata) return {};
        const auto hook = native_zlib_probe ? inert_native_zlib_probe_metadata(build) : std::optional<fs::path>{};
        const auto links = target.value("linkLibraries", Json::array());
        const bool native_math = std::any_of(links.begin(), links.end(), [](const Json &link) {
            return link.value("fragment","") == "m";
        });
        const auto verified = verify_trace(root,build,namespace_path,public_generated,*metadata,hook,
            target.at("name").get<std::string>(),native_math,native_threads);
        if (!verified) return {};
        for (const auto &file : *verified) {
            const auto relative = file.lexically_relative(build);
            if (exists_any(root / relative) || root / relative != fs::weakly_canonical(root / relative)) return {};
            plan.generated.push_back(relative.generic_string());
        }
        std::sort(plan.generated.begin(),plan.generated.end());
        std::sort(plan.exported.begin(),plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
