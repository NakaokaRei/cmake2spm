#include "installed_split_trace.hpp"
#include "installed_source_list.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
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

bool protected_trace_variable(const std::string &key) {
    return custom_configuration(key) || key == "CMAKE_ROOT" ||
           key == "CMAKE_FIND_PACKAGE_PREFER_CONFIG" || key == "CMAKE_FIND_ROOT_PATH" ||
           key == "CMAKE_FIND_PACKAGE_REDIRECTS_DIR";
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

} // namespace

std::optional<ConfiguredSplitInputs> verify_split_configure_outputs(
    const fs::path &root, const fs::path &build,
    const std::map<fs::path, std::size_t> &directories, const fs::path &public_dir,
    const fs::path &target_dir, const std::optional<fs::path> &hook,
    const SplitInstallMetadata &metadata, const std::set<fs::path> &sources, bool unused_threads, const std::string &target_name) {
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    if (!regular(trace) || fs::file_size(trace) > 16 * 1024 * 1024 || !cache_is_local(build, hook)) return {};
    std::ifstream stream(trace);
    std::string line;
    if (!std::getline(stream, line) || Json::parse(line).at("version").at("major") != 1) return {};
    std::set<fs::path> seen, children;
    ConfiguredSplitInputs outputs;
    bool package_helpers = false, cpack = false, threads_seen = false;
    std::optional<fs::path> source_list;
    bool source_list_included = false, source_input_read = false;
    std::optional<fs::path> module_directory, local_module;
    bool local_module_seen = false;
    std::map<std::string, fs::path> functions;
    static const std::set<std::string> standard_modules{
        "CheckIncludeFiles","CheckTypeSize","CheckFunctionExists","CheckSymbolExists",
        "CheckCSourceCompiles","CheckStructHasMember","CheckLibraryExists","CheckCCompilerFlag",
        "CheckCXXCompilerFlag","GNUInstallDirs","CMakePackageConfigHelpers","CPack"};
    const auto unshadowed = [&](const std::string &name) {
        return !module_directory || !exists_any(*module_directory / (name + ".cmake"));
    };
    static const std::set<std::string> pure_commands{
        "set","option","if","else","elseif","endif","foreach","endforeach","string","list",
        "function","endfunction","macro","endmacro","check_symbol_exists","check_include_files",
        "check_c_source_compiles","check_function_exists","check_library_exists","check_struct_has_member",
        "check_type_size","check_c_compiler_flag","check_cxx_compiler_flag","get_property","mark_as_advanced"};

    // No external modules, generators or writes in this bounded layout.
    static const std::set<std::string> commands{
        "cmake_minimum_required","project","add_subdirectory","add_library",
        "set","option","if","else","elseif","endif","target_include_directories",
        "target_compile_definitions","target_compile_options","set_target_properties",
        "install","configure_file","include","configure_package_config_file","write_basic_package_version_file","file","find_package",
        "add_definitions","target_link_libraries"};
    while (std::getline(stream, line)) {
        const auto entry = Json::parse(line);
        const fs::path file(entry.value("file", ""));
        if (!within(root, file) || !regular(file)) return {};
        const auto relative = file.parent_path().lexically_relative(root);
        const auto known = directories.find(relative);
        const auto frame = entry.value("frame", 0);
        const auto global = entry.value("global_frame", 0);
        const bool in_module = local_module && file == *local_module;
        if (frame < 1 || frame > 8 || global < frame || global > 8) return {};
        const bool direct = !in_module && frame == 1 && known != directories.end() && global == known->second + 1;
        const bool source_helper = !in_module && relative == "." && frame == 2 && global == directories.at(target_dir) + 2;
        if (in_module) {
            if (frame < 2 || global != frame) return {};
            local_module_seen = true;
        } else {
            if (file.filename() != "CMakeLists.txt" || known == directories.end() ||
                (!direct && !(relative == "." && frame == 2 && (global == 2 || source_helper)))) return {};
            seen.insert(relative);
        }
        const auto command = lower(entry.at("cmd").get<std::string>());
        const auto &args = entry.at("args");
        const bool pure = pure_commands.count(command) || functions.count(command);
        if (!pure && !commands.count(command)) return {};
        if (!direct && !pure && !(in_module && command == "include") &&
            !(source_helper && command == "file")) return {};
        if (command == "function" || command == "macro") {
            if ((!direct && !(in_module && frame == 2)) || args.empty() || functions.size() >= 32) return {};
            const auto name = lower(args.at(0).get<std::string>());
            static const std::set<std::string> reserved{
                "execute_process","add_custom_command","add_custom_target","cmake_language","load_cache"};
            if (!std::regex_match(name, std::regex("[a-z_][a-z0-9_]*")) || commands.count(name) ||
                pure_commands.count(name) || reserved.count(name) || !functions.emplace(name, file).second) return {};
        }
        if (command == "list" && args.size() >= 2 && args.at(1) == "CMAKE_MODULE_PATH") {
            if (!direct || relative != "." || module_directory || args.size() != 3 || args.at(0) != "APPEND") return {};
            fs::path path(args.at(2).get<std::string>());
            if (path.filename().empty()) path = path.parent_path();
            if (path.parent_path() != root || path != fs::canonical(path) || !fs::is_directory(path)) return {};
            module_directory = path;
            // Prevent an approved CMake module from being shadowed by a
            // project-local module regardless of the order of include calls.
            for (const auto &name : standard_modules) if (!unshadowed(name)) return {};
            if (!unshadowed("FindThreads")) return {};
            continue;
        }
        if (pure)
            for (const auto &arg : args)
                if (arg.is_string() && protected_trace_variable(arg.get<std::string>())) return {};
        if (command == "add_subdirectory") {
            if (args.size() != 1) return {};
            const fs::path name(args.at(0).get<std::string>());
            if (name != name.filename() || name == "." || name == ".." || name.empty()) return {};
            const auto child = (relative / name).lexically_normal();
            if (!directories.count(child) || !children.insert(child).second) return {};
        } else if (command == "find_package") {
            if (!unused_threads || threads_seen || relative != "." || !unshadowed("FindThreads") ||
                (args != Json::array({"Threads"}) && args != Json::array({"Threads","REQUIRED"}))) return {};
            threads_seen = true;
        } else if (command == "file") {
            if (source_helper && args.size() == 3 && args.at(0) == "READ") {
                const auto input = root / target_dir / args.at(1).get<std::string>();
                if (source_input_read || input.parent_path() != root / target_dir || !regular(input) ||
                    input.extension() != ".inc" || protected_trace_variable(args.at(2).get<std::string>())) return {};
                source_input_read = true;
                continue;
            }
            if (direct && relative != "." && relative != public_dir && relative != target_dir &&
                args.size() == 4 && args.at(0) == "GLOB" && args.at(2) == "." &&
                std::regex_match(args.at(3).get<std::string>(), std::regex(R"(\*\.[1-9])")) &&
                !protected_trace_variable(args.at(1).get<std::string>())) continue;
            if ((!source_helper && relative != target_dir) || (source_helper && !source_input_read) ||
                args.size() != 3 || args.at(0) != "WRITE" || source_list) return {};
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
            const auto name = args.at(0).get<std::string>();
            if (in_module) {
                if ((name != "CheckCCompilerFlag" && name != "CheckCXXCompilerFlag") || !unshadowed(name)) return {};
                continue;
            }
            if (relative != ".") return {};
            if (standard_modules.count(name) && !unshadowed(name)) return {};
            if (args.at(0) == "CMakePackageConfigHelpers") {
                if (package_helpers) return {};
                package_helpers = true;
            } else if (args.at(0) == "CPack") {
                if (cpack) return {};
                cpack = true;
            } else if (standard_modules.count(name)) {
                continue;
            } else {
                if (!module_directory || local_module || !std::regex_match(name, std::regex("[A-Za-z_][A-Za-z0-9_]*")))
                    return {};
                const auto script = *module_directory / (name + ".cmake");
                if (!regular(script) || fs::file_size(script) > 2 * 1024 * 1024) return {};
                local_module = script;
            }
        } else if (command == "target_link_libraries") {
            // CMake probes may supply an empty evaluated list. Any actual
            // link input is outside the standalone installed-header proof.
            if (relative != target_dir || args.size() < 2 || args.at(0) != target_name ||
                (args.at(1) != "PUBLIC" && args.at(1) != "PRIVATE")) return {};
            for (std::size_t i = 2; i < args.size(); ++i) if (args.at(i) != "") return {};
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
                !portable(input) || (input.extension() != ".in" && input.extension() != ".cmake") || input.stem() != output.filename() ||
                output.parent_path() != build || output.extension() != ".h" ||
                !outputs.headers.emplace(output, relative).second) return {};
        }
    }
    if (!stream.eof() || seen.size() != directories.size() || children.size() + 1 != directories.size() ||
        outputs.headers.size() < 2 || outputs.metadata != metadata.configured_files || threads_seen != unused_threads ||
        (local_module && !local_module_seen) || (module_directory && !local_module)) return {};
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

} // namespace cmake2spm
