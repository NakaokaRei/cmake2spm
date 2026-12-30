#include "installed_trace_layout.hpp"
#include "installed_header_layout.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <regex>

namespace cmake2spm {
namespace {

const std::set<std::string> root_commands{
    "cmake_minimum_required", "project", "option", "if", "elseif", "else", "endif",
    "set", "unset", "list", "string", "message", "foreach", "endforeach", "function", "endfunction",
    "add_library", "add_custom_target", "add_definitions", "include_directories", "add_compile_options",
    "target_include_directories", "target_link_libraries", "target_compile_definitions", "target_compile_options",
    "set_target_properties", "install", "configure_file", "file", "execute_process", "add_subdirectory",
    "include", "check_symbol_exists", "check_include_file", "check_include_files", "check_type_size",
    "check_c_source_compiles", "configure_package_config_file"};
const std::set<std::string> standard_modules{
    "CTest", "CheckSymbolExists", "CheckIncludeFile", "CheckIncludeFiles", "CheckCSourceCompiles",
    "CheckTypeSize", "CPack", "GNUInstallDirs", "CMakePackageConfigHelpers"};
const std::set<std::string> custom_configuration_keys{
    "CMAKE_MODULE_PATH", "CMAKE_PREFIX_PATH", "CMAKE_TOOLCHAIN_FILE", "CMAKE_PROJECT_TOP_LEVEL_INCLUDES",
    "CMAKE_PROJECT_INCLUDE", "CMAKE_PROJECT_INCLUDE_BEFORE", "CMAKE_USER_MAKE_RULES_OVERRIDE",
    "CMAKE_USER_MAKE_RULES_OVERRIDE_C"};

bool custom_configuration_key(const std::string &key) {
    return custom_configuration_keys.count(key) ||
        (key.rfind("CMAKE_PROJECT_", 0) == 0 && key.find("_INCLUDE") != std::string::npos);
}

std::string read_bytes(const fs::path &file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) fail("Cannot read configure evidence.");
    return {std::istreambuf_iterator<char>(stream), {}};
}

bool no_custom_configuration(const fs::path &build, const std::optional<fs::path> &inert_hook = {}) {
    const auto cache = build / "CMakeCache.txt";
    if (cache != fs::canonical(cache) || fs::file_size(cache) > 2 * 1024 * 1024) return false;
    std::ifstream stream(cache);
    std::string line;
    while (std::getline(stream, line)) {
        const auto delim = line.find(':');
        const auto equals = line.find('=');
        if (delim == std::string::npos || equals == std::string::npos || delim > equals) continue;
        const auto key = line.substr(0, delim);
        if (custom_configuration_key(key) && equals + 1 != line.size()) {
            if (!inert_hook || key != "CMAKE_PROJECT_TOP_LEVEL_INCLUDES" ||
                line.substr(equals + 1) != inert_hook->string()) return false;
        }
    }
    return stream.eof();
}

std::optional<fs::path> c_compiler(const fs::path &reply) {
    for (const auto &item : fs::directory_iterator(reply)) {
        if (item.path().filename().string().rfind("toolchains-v1-", 0) != 0) continue;
        const auto info = read_reply(item.path());
        for (const auto &toolchain : info.at("toolchains")) {
            if (toolchain.value("language", "") != "C") continue;
            const auto id = toolchain.at("compiler").value("id", "");
            if (id != "GNU" && id != "Clang" && id != "AppleClang") return {};
            const fs::path path(toolchain.at("compiler").at("path").get<std::string>());
            if (!path.is_absolute() || !fs::is_regular_file(path)) return {};
            return fs::canonical(path);
        }
    }
    return {};
}

struct Evidence {
    std::set<fs::path> headers, link_probe_files;
};

std::optional<Evidence> trace_evidence(const fs::path &root, const fs::path &build,
    const fs::path &reply, const std::optional<fs::path> &child,
    const std::set<fs::path> &install_metadata) {
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    if (!fs::is_regular_file(trace) || trace != fs::canonical(trace) ||
        fs::file_size(trace) > 16 * 1024 * 1024 || !no_custom_configuration(build)) return {};
    const auto root_script = root / "CMakeLists.txt";
    const auto child_script = child ? root / *child / "CMakeLists.txt" : fs::path{};
    if (root_script != fs::canonical(root_script) ||
        (child && (!fs::is_regular_file(child_script) || child_script != fs::canonical(child_script)))) return {};
    const auto compiler = c_compiler(reply);
    std::ifstream stream(trace);
    std::string line;
    if (!std::getline(stream, line) || Json::parse(line).at("version").at("major") != 1) return {};
    Evidence evidence;
    bool child_entered = false, child_seen = false;
    std::set<std::string> local_functions;
    while (std::getline(stream, line)) {
        const auto record = Json::parse(line);
        const auto file = fs::path(record.value("file", ""));
        auto command = record.value("cmd", "");
        std::transform(command.begin(), command.end(), command.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto &args = record.at("args");
        if (file == child_script && child) {
            child_seen = true;
            // Only a configure-only documentation child: no file creation,
            // local target, included script, or opaque child operation.
            if (command == "find_package") {
                if (args != Json::array({"Doxygen"})) return {};
            } else if (command != "if" && command != "else" && command != "endif" && command != "message")
                return {};
            continue;
        }
        if (file != root_script || (!root_commands.count(command) && !local_functions.count(command))) return {};
        if (command == "function") {
            if (args.empty()) return {};
            auto name = args.at(0).get<std::string>();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!std::regex_match(name, std::regex("[a-z][a-z0-9_]*")) ||
                root_commands.count(name) || !local_functions.insert(name).second) return {};
        } else if (command == "set" || command == "unset" || command == "list") {
            for (const auto &arg : args)
                if (arg.is_string() && custom_configuration_key(arg.get<std::string>())) return {};
        } else if (command == "include") {
            if (args.size() != 1 || !standard_modules.count(args.at(0).get<std::string>())) return {};
        } else if (command == "add_subdirectory") {
            if (!child || child_entered || args != Json::array({child->generic_string()})) return {};
            child_entered = true;
        } else if (command == "execute_process") {
            // The only process evidence accepted here is the compiler's
            // read-only native target query, never an arbitrary generator.
            if (!compiler || args.size() != 6 || args.at(0) != "COMMAND" ||
                args.at(2) != "-dumpmachine" || args.at(3) != "ERROR_QUIET" ||
                args.at(4) != "OUTPUT_VARIABLE" ||
                !std::regex_match(args.at(5).get<std::string>(), std::regex("[A-Za-z_][A-Za-z0-9_]*")) ||
                custom_configuration_key(args.at(5).get<std::string>()))
                return {};
            if (fs::canonical(fs::path(args.at(1).get<std::string>())) != *compiler)
                return {};
        } else if (command == "file") {
            const auto operation = args.at(0).get<std::string>();
            static const std::set<std::string> readonly{"READ", "STRINGS", "GLOB", "GLOB_RECURSE", "SIZE", "TIMESTAMP",
                "MD5", "SHA1", "SHA224", "SHA256", "SHA384", "SHA512"};
            if (readonly.count(operation)) continue;
            if (operation != "WRITE" || args.size() != 3) return {};
            const fs::path output(args.at(1).get<std::string>());
            if (output.parent_path() != build || output.extension() != ".sym" ||
                output != fs::canonical(output) || !fs::is_regular_file(output) ||
                fs::file_size(output) > 64 * 1024 || read_bytes(output) != args.at(2).get<std::string>() ||
                !evidence.link_probe_files.insert(output).second) return {};
        } else if (command == "configure_package_config_file") {
            if (args.size() < 2) return {};
            const auto output = build / args.at(1).get<std::string>();
            if (!install_metadata.count(output) || output.extension() != ".cmake" ||
                output != fs::canonical(output)) return {};
        } else if (command == "configure_file") {
            if (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY")) return {};
            const auto source = root / args.at(0).get<std::string>();
            const auto output = build / args.at(1).get<std::string>();
            if (source != fs::canonical(source) || !within(root, source) || !fs::is_regular_file(source) ||
                output != fs::canonical(output) || output.parent_path() != build || !fs::is_regular_file(output)) return {};
            if (!header_extension(output)) {
                if (!install_metadata.count(output)) return {};
                continue;
            }
            if (record.value("frame", 0) != 1 || record.value("global_frame", 0) != 1 ||
                output.extension() != ".h" ||
                (source.extension() != ".in" && source.extension() != ".cmakein") ||
                source.stem() != output.filename() || !evidence.headers.insert(output).second) return {};
        }
    }
    if (!stream.eof() || (child && (!child_entered || !child_seen)) || evidence.headers.empty()) return {};
    return evidence;
}

bool exact_build_directory(const fs::path &build, const std::optional<fs::path> &child,
    std::set<fs::path> expected, const std::set<fs::path> &metadata) {
    static const std::set<std::string> known{
        "Makefile", "build.ninja", "CMakeCache.txt", "cmake_install.cmake", "compile_commands.json",
        ".ninja_deps", ".ninja_log", "cmake2spm-configure-trace.jsonl", "CPackConfig.cmake", "CPackSourceConfig.cmake",
        "CTestTestfile.cmake", "DartConfiguration.tcl"};
    for (const auto &item : fs::recursive_directory_iterator(build)) {
        const auto file = item.path();
        const auto type = item.symlink_status().type();
        if (type == fs::file_type::directory) continue;
        if (type != fs::file_type::regular) return false;
        if (expected.erase(file) || metadata.count(file)) continue;
        if ((file.parent_path() == build || (child && file.parent_path() == build / *child)) &&
            known.count(file.filename().string())) continue;
        if (within(build / "CMakeFiles", file) || within(build / ".cmake", file) ||
            (child && within(build / *child / "CMakeFiles", file))) {
            if (header_extension(file) || file.extension() == ".inc" || file.extension() == ".inl" ||
                file.extension() == ".ipp" || file.extension() == ".tcc") return false;
            continue;
        }
        return false;
    }
    return expected.empty();
}

} // namespace

std::set<fs::path> infer_installed_auxiliary_metadata(
    const fs::path &root, const fs::path &build, const std::string &target_name,
    const std::set<fs::path> &document_candidates, const std::set<fs::path> &install_metadata) {
    try {
        const auto trace = build / "cmake2spm-configure-trace.jsonl";
        if (trace != fs::weakly_canonical(trace) || !fs::is_regular_file(trace) ||
            fs::file_size(trace) > 16 * 1024 * 1024 || !no_custom_configuration(build)) return {};
        const auto script = root / "CMakeLists.txt";
        if (script != fs::canonical(script)) return {};
        std::ifstream stream(trace);
        std::string line;
        if (!std::getline(stream, line) || Json::parse(line).at("version").at("major") != 1) return {};
        std::set<fs::path> verified;
        std::size_t cpack = 0;
        const auto regular = [](const fs::path &path) {
            return path == fs::weakly_canonical(path) && fs::is_regular_file(path) &&
                   fs::file_size(path) <= 2 * 1024 * 1024;
        };
        while (std::getline(stream, line)) {
            const auto record = Json::parse(line);
            if (fs::path(record.value("file", "")) != script) continue;
            auto command = record.value("cmd", "");
            std::transform(command.begin(), command.end(), command.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto &args = record.at("args");
            if (command == "set" || command == "unset" || command == "list")
                for (const auto &arg : args)
                    if (arg.is_string() && custom_configuration_key(arg.get<std::string>())) return {};
            if (record.value("frame", 0) != 1 || record.value("global_frame", 0) != 1) continue;
            if (command == "configure_file" && args.size() == 3 && args.at(2) == "COPYONLY") {
                const auto input = root / args.at(0).get<std::string>();
                const auto output = build / args.at(1).get<std::string>();
                if (!document_candidates.count(output)) continue;
                if (!within(root, input) || !regular(input) || !regular(output) ||
                    (input.extension() != "" && input.extension() != ".txt" && input.extension() != ".md") ||
                    read_bytes(input) != read_bytes(output) || !verified.insert(output).second) return {};
            } else if (command == "export" && args.size() == 4 && args.at(0) == "TARGETS" &&
                       args.at(1) == target_name && args.at(2) == "FILE") {
                const auto output = build / args.at(3).get<std::string>();
                const bool adjacent = std::any_of(install_metadata.begin(), install_metadata.end(),
                    [&](const auto &item) { return item.extension() == ".cmake" && item.parent_path() == output.parent_path(); });
                if (!within(build, output) || output.extension() != ".cmake" || !adjacent || !regular(output) ||
                    !verified.insert(output).second) return {};
            } else if (command == "include" && args == Json::array({"CPack"})) {
                if (++cpack != 1) return {};
            }
        }
        if (!stream.eof()) return {};
        if (cpack == 1)
            for (const auto *name : {"CPackConfig.cmake", "CPackSourceConfig.cmake"}) {
                const auto output = build / name;
                if (exists_any(output) && regular(output)) verified.insert(output);
            }
        return verified;
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<InstalledHeaderPlan> infer_traced_root_install_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const Json &headers, const fs::path &reply, const fs::path &root,
    const fs::path &build_root, const std::set<fs::path> &install_metadata) {
    try {
        if (target.at("paths") != Json{{"source", "."}, {"build", "."}}) return {};
        const auto &directories = configuration.at("directories");
        if (directories.empty() || directories.size() > 2) return {};
        std::optional<fs::path> child;
        std::size_t roots_count = 0;
        for (const auto &directory : directories) {
            if (directory.at("source") == "." && directory.at("build") == ".") { ++roots_count; continue; }
            const fs::path path(directory.at("source").get<std::string>());
            if (child || !directory.contains("parentIndex") || path.empty() || path == "." || path == ".." ||
                path != path.filename() || directory.at("build") != path.generic_string()) return {};
            child = path;
        }
        if (roots_count != 1) return {};
        for (const auto &candidate : configuration.at("targets"))
            if (candidate.at("id") != entry.at("id") &&
                read_reply(reply_file(reply, candidate)).value("type", "") != "UTILITY") return {};
        const auto &group = target.at("compileGroups").at(0);
        if (group.value("language", "") != "C") return {};
        const std::set<fs::path> roots{root, build_root};
        for (const auto &includes : {target.at("interfaceIncludes"), group.at("includes")}) {
            std::set<fs::path> seen;
            for (const auto &include : includes) {
                const fs::path dir(include.at("path").get<std::string>());
                if (!ordinary_installed_include(include) || !roots.count(dir) ||
                    dir != fs::canonical(dir) || !seen.insert(dir).second) return {};
            }
            if (seen != roots) return {};
        }
        const auto evidence = trace_evidence(root, build_root, reply, child, install_metadata);
        if (!evidence) return {};
        auto metadata = install_metadata;
        metadata.insert(evidence->link_probe_files.begin(), evidence->link_probe_files.end());
        if (!exact_build_directory(build_root, child, evidence->headers, metadata)) return {};
        InstalledHeaderPlan plan;
        std::set<fs::path> listed, public_generated;
        std::set<std::string> names;
        bool compiled = false;
        for (const auto &source : target.at("sources")) {
            const auto file = root / source.at("path").get<std::string>();
            if (file != fs::canonical(file) || !fs::is_regular_file(file) ||
                source.value("isGenerated", false) || !listed.insert(file).second) return {};
            if (within(build_root, file)) {
                if (source.contains("compileGroupIndex") || !evidence->headers.count(file)) return {};
            } else if (file.parent_path() != root) return {};
            if (source.contains("compileGroupIndex")) {
                if (source.at("compileGroupIndex") != 0 || file.extension() != ".c") return {};
                compiled = true;
            }
        }
        if (!compiled) return {};
        for (const auto &path : headers) {
            const auto file = root / path.get<std::string>();
            if (file != fs::canonical(file) || !fs::is_regular_file(file) || !roots.count(file.parent_path()) ||
                file.extension() != ".h") return {};
            auto name = file.filename().generic_string();
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!names.insert(name).second) return {};
            if (within(build_root, file)) {
                if (!evidence->headers.count(file) || !public_generated.insert(file).second) return {};
                plan.exported.push_back(file.lexically_relative(build_root).generic_string());
            } else plan.exported.push_back(file.lexically_relative(root).generic_string());
        }
        bool private_unlisted = false;
        for (const auto &file : evidence->headers) {
            const auto relative = file.lexically_relative(build_root);
            const auto mirror = root / relative;
            if (exists_any(mirror) || mirror != fs::weakly_canonical(mirror)) return {};
            if (!public_generated.count(file) && !listed.count(file)) private_unlisted = true;
            plan.generated.push_back(relative.generic_string());
        }
        if (!private_unlisted || public_generated.empty()) return {};
        std::sort(plan.generated.begin(), plan.generated.end());
        std::sort(plan.exported.begin(), plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<InstalledHeaderPlan> infer_private_root_install_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const Json &headers, const fs::path &root, const fs::path &build,
    const std::set<fs::path> &install_metadata, const fs::path &reply) {
    try {
        if (target.at("paths") != Json{{"source","."},{"build","."}} ||
            populated(target, "interfaceIncludes") || configuration.at("directories").size() != 1)
            return {};
        for (const auto &candidate : configuration.at("targets"))
            if (candidate.at("id") != entry.at("id") &&
                read_reply(reply_file(reply, candidate)).value("type", "") != "UTILITY") return {};
        const auto &group = target.at("compileGroups").at(0);
        if (group.value("language", "") != "C" || group.at("includes").size() != 2) return {};
        fs::path source_include;
        bool binary_include = false;
        for (const auto &include : group.at("includes")) {
            const fs::path path(include.at("path").get<std::string>());
            if (!ordinary_installed_include(include) || path != fs::canonical(path) ||
                !fs::is_directory(path)) return {};
            if (path == build) { if (binary_include) return {}; binary_include = true; }
            else { if (!source_include.empty() || path.parent_path() != root) return {}; source_include = path; }
        }
        if (!binary_include || source_include.empty()) return {};
        const auto trace = build / "cmake2spm-configure-trace.jsonl", script = root / "CMakeLists.txt";
        // This path enters install_metadata only if the converter installed
        // the native-zlib probe and verified its unchanged, inert contents.
        const auto probe = build / "cmake2spm-native-zlib.cmake";
        const auto hook = install_metadata.count(probe) ? std::optional<fs::path>{probe} : std::nullopt;
        if (trace != fs::weakly_canonical(trace) || !fs::is_regular_file(trace) ||
            fs::file_size(trace) > 16 * 1024 * 1024 || script != fs::canonical(script) ||
            !no_custom_configuration(build, hook)) return {};
        std::ifstream stream(trace);
        std::string line;
        if (!std::getline(stream, line) || Json::parse(line).at("version").at("major") != 1) return {};
        std::set<fs::path> scripts, seen, generated, ephemeral, metadata = install_metadata;
        std::set<std::string> commands = root_commands, local_functions;
        for (const auto *name : {"macro","endmacro","break","math","get_property","mark_as_advanced","check_c_source_runs",
                                "write_basic_package_version_file"}) commands.insert(name);
        const std::set<std::string> modules{"CheckCSourceCompiles","CheckIncludeFiles","CheckTypeSize",
                                             "CheckCSourceRuns","CMakePackageConfigHelpers","GNUInstallDirs"};
        std::map<fs::path, fs::path> packaging_outputs;
        std::set<std::pair<fs::path, fs::path>> packaging_roots;
        while (std::getline(stream, line)) {
            const auto record = Json::parse(line);
            const fs::path file(record.value("file", ""));
            const bool top = file == script;
            if (!top && !scripts.count(file)) return {};
            if (!top) seen.insert(file);
            auto command = record.value("cmd", "");
            std::transform(command.begin(), command.end(), command.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto &args = record.at("args");
            if (!commands.count(command) && !local_functions.count(command)) return {};
            if (command == "function" || command == "macro") {
                if (args.empty()) return {};
                auto name = args.at(0).get<std::string>();
                std::transform(name.begin(), name.end(), name.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (!std::regex_match(name, std::regex("[a-z][a-z0-9_]*")) ||
                    commands.count(name) || !local_functions.insert(name).second) return {};
            } else if (command == "set" || command == "unset" || command == "list") {
                for (const auto &arg : args)
                    if (arg.is_string() && custom_configuration_key(arg.get<std::string>())) return {};
            } else if (command == "include") {
                if (args.size() != 1) return {};
                const auto include = args.at(0).get<std::string>();
                if (modules.count(include)) continue;
                const auto local = root / include;
                if (!top || record.value("frame",0) != 1 || record.value("global_frame",0) != 1 ||
                    local.extension() != ".cmake" || local.parent_path().parent_path() != root ||
                    local != fs::canonical(local) || !fs::is_regular_file(local) ||
                    !scripts.insert(local).second) return {};
            } else if (command == "file") {
                const auto op = args.at(0).get<std::string>();
                if (!top || args.size() < 2 || record.value("frame",0) != 1 ||
                    record.value("global_frame",0) != 1) return {};
                const fs::path output(args.at(1).get<std::string>());
                // Ephemeral linker feature-check scripts are not compilation
                // headers; only an exact root WRITE/REMOVE pair is accepted.
                if (output.parent_path() != build || output.extension() != ".map" || exists_any(output)) return {};
                if (op == "WRITE" && args.size() == 3 && args.at(2).get<std::string>().size() <= 64 * 1024) {
                    if (!ephemeral.insert(output).second) return {};
                } else if (op == "REMOVE" && args.size() == 2) {
                    if (!ephemeral.erase(output)) return {};
                } else return {};
            } else if (command == "execute_process" || command == "add_subdirectory") return {};
            else if (command == "configure_file") {
                if (record.value("frame",0) != (top ? 1 : 2) ||
                    record.value("global_frame",0) != (top ? 1 : 2)) return {};
                if (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY") &&
                    !(args.size() == 4 && args.at(2) == "IMMEDIATE" && args.at(3) == "@ONLY")) return {};
                const auto input = root / args.at(0).get<std::string>();
                const auto output = build / args.at(1).get<std::string>();
                if (!within(root,input) || input != fs::canonical(input) || !fs::is_regular_file(input) ||
                    input.extension() != ".in" || input.stem() != output.filename() ||
                    !within(build,output) || output != fs::canonical(output) || !fs::is_regular_file(output))
                    return {};
                if (top && output.parent_path() == build && output.extension() == ".h") {
                    if (input.parent_path() != source_include || !generated.insert(output).second) return {};
                } else if (top && output.parent_path() == build &&
                           (output.extension() == ".map" || output.extension() == ".cmake")) {
                    if (!metadata.insert(output).second) return {};
                } else if (!top && output.parent_path().parent_path() == build &&
                           input.parent_path().parent_path() == root && !header_extension(output) &&
                           (output.extension() == "" || output.extension() == ".spec" || output.extension() == ".pc")) {
                    if (!packaging_outputs.emplace(output,input).second) return {};
                    if (install_metadata.count(output) && output.extension() == ".pc")
                        packaging_roots.emplace(output.parent_path(), input.parent_path());
                } else return {};
            } else if (command == "write_basic_package_version_file" || command == "configure_package_config_file") {
                if (top || args.size() < 2) return {};
                const auto output = build / args.at(command == "write_basic_package_version_file" ? 0 : 1).get<std::string>();
                if (!install_metadata.count(output) || output.extension() != ".cmake" ||
                    output != fs::canonical(output)) return {};
            }
        }
        if (!stream.eof() || seen != scripts || !ephemeral.empty() || generated.empty()) return {};
        for (const auto &[output,input] : packaging_outputs) {
            if (!packaging_roots.count({output.parent_path(),input.parent_path()})) return {};
            metadata.insert(output);
        }
        if (!exact_build_directory(build, {}, generated, metadata)) return {};
        InstalledHeaderPlan plan;
        std::set<std::string> names;
        bool public_source = false, public_generated = false, compiled = false;
        for (const auto &item : headers) {
            const auto path = root / item.get<std::string>();
            if (path != fs::canonical(path) || !fs::is_regular_file(path) ||
                path.extension() != ".h") return {};
            auto name = path.filename().generic_string();
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
            std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!names.insert(name).second) return {};
            if (path.parent_path() == source_include) public_source = true;
            else if (generated.count(path)) public_generated = true;
            else return {};
            plan.exported.push_back(path.parent_path() == build ? path.filename().generic_string()
                                                                  : path.lexically_relative(root).generic_string());
        }
        if (!public_source || !public_generated) return {};
        for (const auto &source : target.at("sources")) {
            const auto path = root / source.at("path").get<std::string>();
            if (source.value("isGenerated",false) || path != fs::canonical(path) || !fs::is_regular_file(path)) return {};
            if (source.contains("compileGroupIndex")) {
                if (source.at("compileGroupIndex") != 0 || path.extension() != ".c" ||
                    !within(source_include,path)) return {};
                compiled = true;
            } else if (!within(source_include,path) && !generated.count(path)) return {};
        }
        if (!compiled) return {};
        for (const auto &path : generated) {
            const auto mirror = root / path.filename();
            if (exists_any(mirror) || mirror != fs::weakly_canonical(mirror)) return {};
            plan.generated.push_back(path.filename().generic_string());
        }
        std::sort(plan.generated.begin(),plan.generated.end());
        std::sort(plan.exported.begin(),plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
