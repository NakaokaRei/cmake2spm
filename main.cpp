#include <nlohmann/json.hpp>

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Strings = std::vector<std::string>;

[[noreturn]] void fail(const std::string &message) { throw std::runtime_error(message); }
[[noreturn]] void os_error(const std::string &message) {
    throw std::system_error(errno, std::generic_category(), message);
}

struct TempDirectory {
    fs::path path;
    TempDirectory() {
        auto pattern = (fs::temp_directory_path() / "cmake2spm-XXXXXX").string();
        if (!mkdtemp(pattern.data())) os_error("mkdtemp");
        path = pattern;
    }
    ~TempDirectory() { std::error_code ignored; fs::remove_all(path, ignored); }
    TempDirectory(const TempDirectory &) = delete;
    TempDirectory &operator=(const TempDirectory &) = delete;
};

void run(Strings command) {
    std::vector<char *> argv;
    for (auto &value : command) argv.push_back(value.data());
    argv.push_back(nullptr);
    pid_t pid;
    const int result = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
    if (result != 0) throw std::system_error(result, std::generic_category(), command[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) os_error("waitpid");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) fail(command[0] + " failed");
}

void create_file(const fs::path &file, const std::string &content) {
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) os_error("Cannot create " + file.string());
    for (std::size_t offset = 0; offset < content.size();) {
        const auto count = write(fd, content.data() + offset, content.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            const int error = count < 0 ? errno : EIO;
            close(fd);
            unlink(file.c_str());
            throw std::system_error(error, std::generic_category(), "Cannot write " + file.string());
        }
        offset += static_cast<std::size_t>(count);
    }
    if (close(fd) != 0) {
        const int error = errno;
        unlink(file.c_str());
        throw std::system_error(error, std::generic_category(), "Cannot close " + file.string());
    }
}

Json read(const fs::path &path) {
    std::ifstream stream(path);
    if (!stream) fail("Cannot read " + path.string());
    return Json::parse(stream);
}

bool within(const fs::path &root, const fs::path &path) {
    auto rel = path.lexically_relative(root);
    return !rel.empty() && !rel.is_absolute() && *rel.begin() != "..";
}
bool exists_any(const fs::path &path) { return fs::exists(fs::symlink_status(path)); }

std::string swift(const std::string &value) {
    static const std::regex supported("[A-Za-z0-9_./+= -]*");
    if (!std::regex_match(value, supported)) fail("Unsupported Swift string: " + value);
    return Json(value).dump();
}

std::string join(const Strings &values) {
    std::string output;
    for (const auto &value : values) {
        if (!output.empty()) output += ", ";
        output += value;
    }
    return output;
}
bool populated(const Json &obj, const std::string &key) {
    if (!obj.contains(key) || obj.at(key).is_null()) return false;
    const auto &value = obj.at(key);
    return value.is_boolean() ? value.get<bool>() : !value.empty();
}

Strings split_flags(const std::string &flags) {
    Strings result;
    std::string token;
    char quote = 0;
    bool started = false;
    for (std::size_t i = 0; i < flags.size(); ++i) {
        char ch = flags[i];
        if (ch == '\\' && quote != '\'') {
            if (++i == flags.size()) fail("Truncated escape in compile flags");
            if (quote == '"' && flags[i] != '"' && flags[i] != '\\') token += '\\';
            token += flags[i]; started = true;
        } else if (quote) {
            if (ch == quote) quote = 0;
            else token += ch;
        } else if (ch == '\'' || ch == '"') {
            started = true; quote = ch;
        } else if (std::isspace(static_cast<unsigned char>(ch))) {
            if (started) { result.push_back(token); token.clear(); started = false; }
        } else {
            token += ch; started = true;
        }
    }
    if (quote) fail("Unterminated quote in compile flags");
    if (started) result.push_back(token);
    return result;
}

void strip_native_arch(Strings &flags) {
    const auto arch = std::find(flags.begin(), flags.end(), "-arch");
    if (arch == flags.end()) return;
    utsname host{};
    if (uname(&host) != 0) os_error("uname");
    const std::string machine = host.machine;
    if (std::string(host.sysname) != "Darwin" ||
        std::count(flags.begin(), flags.end(), "-arch") != 1 || arch + 1 == flags.end() ||
        (machine != "arm64" && machine != "x86_64") || *(arch + 1) != machine)
        fail("Cross-architecture or universal CMake compilation is not supported.");
    flags.erase(arch, arch + 2);
}

const char *usage =
    "Usage: cmake2spm PROJECT TARGET (--headers DIR | --header FILE... | --export-header FILE...) "
    "[--cmake-source DIR] [--module-name NAME] [--link-library NAME[@linux|@macos] ...] "
    "[--stage-dir NEW_DIR --generated-header BUILD_HEADER[=STAGED_ALIAS] ...] "
    "[-DNAME=VALUE ...] [--omit-flag=FLAG ...]";

struct Options {
    fs::path project, stage_dir;
    std::string target, module_name, headers, cmake_source = ".";
    Strings header, defines, omit, extra_libraries, generated_headers, exported_headers;
};

Options parse(int argc, char **argv) {
    Options o;
    Strings positional;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&] {
            const auto equal = arg.find('=');
            if (equal != std::string::npos) return arg.substr(equal + 1);
            if (++i >= argc) fail("Missing value for " + arg);
            return std::string(argv[i]);
        };
        const auto option = arg.substr(0, arg.find('='));
        if (option == "--headers") o.headers = value();
        else if (option == "--header") o.header.push_back(value());
        else if (option == "--export-header") o.exported_headers.push_back(value());
        else if (option == "--cmake-source") o.cmake_source = value();
        else if (option == "--module-name") o.module_name = value();
        else if (option == "--link-library") o.extra_libraries.push_back(value());
        else if (option == "--stage-dir") o.stage_dir = value();
        else if (option == "--generated-header") o.generated_headers.push_back(value());
        else if (option == "--omit-flag") o.omit.push_back(value());
        else if (arg == "-D") o.defines.push_back(value());
        else if (arg.rfind("-D", 0) == 0) o.defines.push_back(arg.substr(2));
        else if (!arg.empty() && arg[0] == '-') fail("Unknown option: " + arg);
        else positional.push_back(arg);
    }
    const int header_modes = !o.headers.empty() + !o.header.empty() + !o.exported_headers.empty();
    if (positional.size() != 2 || header_modes != 1) fail(usage);
    o.project = positional[0];
    o.target = positional[1];
    if (o.module_name.empty()) o.module_name = o.target;
    if (!std::regex_match(o.module_name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
        fail("Set --module-name to a valid Swift module identifier.");
    for (const auto &d : o.defines)
        if (d.empty() || d.find('=') == std::string::npos) fail("Expected -DNAME=VALUE");
    if (!o.generated_headers.empty() && o.stage_dir.empty())
        fail("--generated-header requires --stage-dir to protect the original checkout.");
    if (!o.exported_headers.empty() && o.stage_dir.empty())
        fail("--export-header requires --stage-dir to protect the original checkout.");
    if (!o.stage_dir.empty() && fs::path(o.cmake_source).lexically_normal() != ".")
        fail("Staged mode currently requires CMakeLists.txt at the project root.");
    return o;
}

bool header_extension(const fs::path &path) {
    const auto extension = path.extension();
    return extension == ".h" || extension == ".hpp" || extension == ".hh" || extension == ".hxx";
}

void copy_checkout(const fs::path &source, const fs::path &staged) {
    for (auto entry = fs::recursive_directory_iterator(source); entry != fs::recursive_directory_iterator(); ++entry) {
        const auto name = entry->path().filename();
        if (name == ".git" || name == ".build" || name == ".swiftpm") {
            entry.disable_recursion_pending();
            continue;
        }
        const auto status = entry->symlink_status();
        const auto destination = staged / entry->path().lexically_relative(source);
        if (fs::is_directory(status)) fs::create_directory(destination);
        else if (fs::is_regular_file(status)) fs::copy_file(entry->path(), destination);
        else fail("Staged mode only copies regular files and directories: " + entry->path().string());
    }
}

void convert(const Options &o) {
    const auto root = fs::weakly_canonical(o.project);
    const auto manifest = root / "Package.swift";
    if (exists_any(manifest)) fail("Package.swift already exists; refusing to overwrite it.");
    const auto cmake_root = fs::weakly_canonical(root / o.cmake_source);
    if (!within(root, cmake_root) || !fs::is_regular_file(cmake_root / "CMakeLists.txt"))
        fail("Expected CMakeLists.txt inside the package root.");
    const bool generate_module = !o.header.empty();
    const bool export_headers = !o.exported_headers.empty();
    const auto auxiliary = root / "SwiftPMHeaders";
    const auto header_root = fs::weakly_canonical(export_headers ? auxiliary / o.module_name
                                      : generate_module ? auxiliary : root / o.headers);
    if (header_root == root || !within(root, header_root)) fail("Public headers must be in a subdirectory.");
    std::string modulemap;
    if ((export_headers || generate_module) && exists_any(auxiliary))
        fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    if (!generate_module && !export_headers && !fs::is_directory(header_root))
        fail("The public header directory does not exist.");
    if (generate_module) {
        modulemap = "module " + o.module_name + " {\n";
        for (const auto &header : std::set<std::string>(o.header.begin(), o.header.end())) {
            const auto path = fs::weakly_canonical(root / header);
            if (!within(root, path) || !header_extension(path) || !fs::is_regular_file(path))
                fail("Expected an existing C or C++ header in the package: " + header);
            modulemap += "  header " + swift("../" + path.lexically_relative(root).generic_string()) + "\n";
        }
        modulemap += "  export *\n}\n";
    }

    const TempDirectory build;
    const auto query = build.path / ".cmake/api/v1/query/codemodel-v2";
    fs::create_directories(query.parent_path());
    create_file(query, "");
    Strings command{"cmake", "-S", cmake_root.string(), "-B", build.path.string()};
    for (const auto &d : o.defines) command.push_back("-D" + d);
    run(command);
    std::set<fs::path> approved_headers;
    const auto build_root = fs::canonical(build.path);
    std::map<fs::path, fs::path> staged_headers;
    const auto relative_header = [](const std::string &value) {
        const fs::path raw(value);
        const auto normalized = raw.lexically_normal();
        if (raw.empty() || raw.is_absolute() || normalized.empty() ||
            *normalized.begin() == ".." || !header_extension(normalized))
            fail("Expected a relative header path: " + value);
        return normalized;
    };
    for (const auto &requested : o.generated_headers) {
        const auto equals = requested.find('=');
        const auto relative = relative_header(requested.substr(0, equals));
        const auto generated = fs::weakly_canonical(build_root / relative);
        if (!within(build_root, generated) || !fs::is_regular_file(generated))
            fail("Missing generated header inside the configure directory: " + relative.string());
        approved_headers.insert(generated);
        const auto stage = [&](const fs::path &at, bool alias) {
            const auto destination = fs::weakly_canonical(root / at);
            if (!within(root, destination) || destination != root / at)
                fail("Generated header would follow a source symlink: " + at.string());
            if (alias && exists_any(destination))
                fail("Generated header alias would overwrite a staged input: " + at.string());
            const auto [entry, inserted] = staged_headers.emplace(destination, generated);
            if (!inserted && entry->second != generated)
                fail("Different generated headers map to the same staged path: " + at.string());
        };
        stage(relative, false);
        if (equals != std::string::npos) {
            const auto alias = relative_header(requested.substr(equals + 1));
            if (alias != relative) stage(alias, true);
        }
    }
    for (const auto &[destination, generated] : staged_headers) {
        fs::create_directories(destination.parent_path());
        fs::copy_file(generated, destination, fs::copy_options::overwrite_existing);
    }
    std::map<fs::path, fs::path> exports;
    for (const auto &requested : o.exported_headers) {
        const auto relative = relative_header(requested);
        const auto path = root / relative;
        if (path != fs::weakly_canonical(path) || !fs::is_regular_file(path))
            fail("Expected an existing staged header without symlinks: " + requested);
        if (!exports.emplace(relative.filename(), path).second)
            fail("Duplicate public header filename: " + relative.filename().string());
    }
    const auto reply = build.path / ".cmake/api/v1/reply";
    fs::path index_path;
    for (const auto &entry : fs::directory_iterator(reply)) {
        if (entry.path().filename().string().rfind("index-", 0) == 0 &&
            entry.path().extension() == ".json") {
            if (!index_path.empty()) fail("Multiple CMake File API indexes in temporary build.");
            index_path = entry.path();
        }
    }
    if (index_path.empty()) fail("Missing CMake File API index.");
    auto json_path = [&](const Json &entry) {
        const auto filename = fs::path(entry.at("jsonFile").get<std::string>());
        if (filename.filename() != filename || filename.extension() != ".json")
            fail("Invalid File API reply filename.");
        return reply / filename;
    };
    const auto index = read(index_path);
    const auto model = read(json_path(index.at("reply").at("codemodel-v2")));
    if (model.at("version").at("major") != 2 || model.at("version").at("minor").get<int>() < 9)
        fail("CMake 4.2+ (codemodel v2.9+) is required.");
    const auto &configurations = model.at("configurations");
    if (configurations.size() != 1) fail("Expected exactly one CMake configuration.");
    std::map<std::string, Json> entries;
    std::string selected_id;
    for (const auto &entry : configurations.at(0).at("targets")) {
        const auto id = entry.at("id").get<std::string>();
        if (!entries.emplace(id, entry).second) fail("Duplicate CMake target ID: " + id);
        if (entry.at("name") != o.target) continue;
        if (!selected_id.empty()) fail("Ambiguous CMake target: " + o.target);
        selected_id = id;
    }
    if (selected_id.empty()) fail("CMake target not found: " + o.target);
    struct Target {
        std::string name;
        bool cxx = false;
        fs::path headers;
        Strings sources, settings, libraries, dependencies;
        std::set<std::string> reachable;
    };
    std::map<std::string, Target> converted;
    std::string cxx_standard;
    std::set<std::string> c_standards;
    std::set<std::string> active, names, converted_sources;
    std::function<const Target &(const std::string &)> analyze;
    analyze = [&](const std::string &id) -> const Target & {
        if (const auto existing = converted.find(id); existing != converted.end()) return existing->second;
        if (!active.insert(id).second) fail("Cycle in linked CMake targets: " + id);
        const auto entry = entries.find(id);
        if (entry == entries.end()) fail("A linked target is not an in-tree build target: " + id);
        const auto target = read(json_path(entry->second));
        Target result;
        result.name = id == selected_id ? o.module_name : target.at("name").get<std::string>();
        if (!std::regex_match(result.name, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
            !names.insert(result.name).second)
            fail("Invalid or duplicate SwiftPM target name: " + result.name);
        result.headers = id == selected_id ? header_root : auxiliary / result.name;

        if (target.at("type") != "STATIC_LIBRARY") fail("Only static libraries are supported.");
        for (const auto *key : {"link", "fileDependencies", "orderDependencies", "objectDependencies"})
            if (populated(target, key)) fail("Custom or object build inputs are not supported: " + result.name);
        auto &libraries = result.libraries;
        std::set<std::string> direct;
        for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"}) {
            for (const auto &link : target.value(key, Json::array())) {
                if (link.contains("id")) {
                    const auto dependency_id = link.at("id").get<std::string>();
                    if (direct.insert(dependency_id).second) {
                        const auto &dependency = analyze(dependency_id);
                        result.dependencies.push_back(swift(dependency.name));
                        result.reachable.insert(dependency_id);
                        result.reachable.insert(dependency.reachable.begin(), dependency.reachable.end());
                    }
                    continue;
                }
                if (link.value("fragment", "") != "m")
                    fail("Unsupported link relationship: " + link.dump());
                if (libraries.empty()) libraries.push_back(".linkedLibrary(\"m\")");
            }
        }
        for (const auto &entry : target.value("dependencies", Json::array())) {
            const auto dependency_id = entry.at("id").get<std::string>();
            if (result.reachable.count(dependency_id) == 0)
                fail("Unsupported non-link build dependency: " + dependency_id);
        }
        for (const auto &source : target.at("sources")) {
            const auto file = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
            if ((source.value("isGenerated", false) || within(build_root, file)) &&
                approved_headers.count(file) == 0)
                fail("Generated input is not an explicitly staged header: " + file.string());
        }
        if (id == selected_id) {
            for (const auto &override : o.extra_libraries) {
                const auto delimiter = override.find('@');
                const auto lib = override.substr(0, delimiter);
                const auto host = delimiter == std::string::npos ? "" : override.substr(delimiter + 1);
                if (!std::regex_match(lib, std::regex("[A-Za-z0-9_+-]+")) ||
                    (delimiter != std::string::npos && host != "linux" && host != "macos"))
                    fail("Expected --link-library NAME or NAME@linux or NAME@macos.");
                const auto unconditioned = ".linkedLibrary(" + swift(lib) + ")";
                if (std::find(libraries.begin(), libraries.end(), unconditioned) != libraries.end()) continue;
                const auto setting = host.empty() ? unconditioned :
                    ".linkedLibrary(" + swift(lib) + ", .when(platforms: [." + (host == "macos" ? "macOS" : "linux") + "]))";
                if (std::find(libraries.begin(), libraries.end(), setting) == libraries.end())
                    libraries.push_back(setting);
            }
        }
        const auto groups = target.value("compileGroups", Json::array());
        if (groups.size() != 1) fail("Expected exactly one homogeneous C or C++ compile group.");
        const auto &group = groups.at(0);
        const auto language = group.at("language").get<std::string>();
        if (language != "C" && language != "CXX") fail("Expected a C or C++ compile group.");
        result.cxx = language == "CXX";
        for (const auto *key : {"precompileHeaders", "sysroot"})
            if (populated(group, key)) fail(std::string("Unsupported compiler setting: ") + key);
        const auto standard = group.value("languageStandard", Json::object()).value("standard", "");
        if (!result.cxx) {
            if (!standard.empty() && standard != "99")
                fail("The only supported explicit C language standard is ISO C99: " + result.name);
            c_standards.insert(standard);
        }
        if (result.cxx) {
            if (standard != "11" && standard != "14" && standard != "17" && standard != "20")
                fail("Expected a C++11, 14, 17 or 20 standard reported by CMake: " + result.name);
        }
        Strings flags;
        for (const auto &fragment : group.value("compileCommandFragments", Json::array())) {
            auto tokens = split_flags(fragment.at("fragment").get<std::string>());
            flags.insert(flags.end(), tokens.begin(), tokens.end());
        }
        strip_native_arch(flags);
        if (result.cxx) {
            // Preserve the explicit dialect instead of silently treating GNU C++ as ISO C++.
            const auto iso_flag = "-std=c++" + standard;
            const auto gnu_flag = "-std=gnu++" + standard;
            bool iso = false, gnu = false;
            for (const auto &flag : flags) {
                if (flag == iso_flag) iso = true;
                else if (flag == gnu_flag) gnu = true;
                else if (flag.rfind("-std=", 0) == 0)
                    fail("C++ target explicitly selects a different standard: " + flag);
            }
            if (iso && gnu) fail("C++ target selects conflicting ISO and GNU dialects: " + result.name);
            const auto dialect = (gnu ? "gnucxx" : "cxx") + standard;
            if (!cxx_standard.empty() && cxx_standard != dialect)
                fail("SwiftPM requires a single C++ standard and dialect across this package.");
            cxx_standard = dialect;
            const auto &mapped_flag = gnu ? gnu_flag : iso_flag;
            flags.erase(std::remove(flags.begin(), flags.end(), mapped_flag), flags.end());
        } else if (standard == "99") {
            // SwiftPM emits the ISO mode from cLanguageStandard; do not drop GNU dialects.
            for (const auto &flag : flags) {
                if (flag.rfind("-std=", 0) == 0 && flag != "-std=c99")
                    fail("C99 target explicitly selects a different C dialect: " + flag);
            }
            flags.erase(std::remove(flags.begin(), flags.end(), "-std=c99"), flags.end());
        }
        Strings unsupported;
        for (const auto &flag : flags)
            if (std::find(o.omit.begin(), o.omit.end(), flag) == o.omit.end()) unsupported.push_back(flag);
        if (!unsupported.empty()) fail("Unmapped compiler flags: " + join(unsupported));
        if (!flags.empty()) std::cerr << "Explicitly omitted compiler flags: " << join(flags) << '\n';

        auto &sources = result.sources;
        auto &settings = result.settings;
        for (const auto &position : group.at("sourceIndexes")) {
            const auto &entry = target.at("sources").at(position.get<std::size_t>());
            const auto path = fs::weakly_canonical(cmake_root / entry.at("path").get<std::string>());
            const auto extension = path.extension();
            const bool valid_extension = result.cxx ?
                (extension == ".cc" || extension == ".cpp" || extension == ".cxx") : extension == ".c";
            if (!within(root, path) || !valid_extension || !fs::is_regular_file(path))
                fail("Expected a supported source file inside the project: " + path.string());
            const auto source = path.lexically_relative(root).generic_string();
            if (!converted_sources.insert(source).second)
                fail("Overlapping source files across linked targets: " + source);
            sources.push_back(swift(source));
        }
        if (sources.empty()) fail("No C or C++ sources found.");
        std::sort(sources.begin(), sources.end());
        for (const auto &include : group.value("includes", Json::array())) {
            auto path = fs::weakly_canonical(include.at("path").get<std::string>());
            if (within(build_root, path)) {
                const auto was_staged = std::any_of(approved_headers.begin(), approved_headers.end(),
                                                    [&](const fs::path &file) { return within(path, file); });
                if (!was_staged) fail("Build includes require an explicitly staged header.");
                path = (root / path.lexically_relative(build_root)).lexically_normal();
            }
            if (include.value("isSystem", false) || !within(root, path) || !fs::is_directory(path))
                fail("External or system include directories are not supported.");
            if (path != result.headers) {
                const auto setting = ".headerSearchPath(" + swift(path.lexically_relative(root).generic_string()) + ")";
                if (std::find(settings.begin(), settings.end(), setting) == settings.end())
                    settings.push_back(setting);
            }
        }
        for (const auto &entry : group.value("defines", Json::array())) {
            const auto value = entry.at("define").get<std::string>();
            const auto equals = value.find('=');
            const auto key = value.substr(0, equals);
            if (!std::regex_match(key, std::regex("[A-Za-z_][A-Za-z0-9_]*"))) fail("Invalid macro: " + key);
            settings.push_back(".define(" + swift(key) +
                               (equals == std::string::npos ? "" : ", to: " + swift(value.substr(equals + 1))) + ")");
        }

        active.erase(id);
        return converted.emplace(id, std::move(result)).first->second;
    };

    const auto &primary = analyze(selected_id);
    if (c_standards.size() > 1)
        fail("SwiftPM uses a package-wide C standard; cannot mix explicit and implicit C modes.");
    const bool uses_c99 = c_standards.count("99") != 0;
    if (generate_module && primary.cxx) modulemap.insert(modulemap.find('\n') + 1, "  requires cplusplus\n");
    const bool needs_auxiliary = generate_module || export_headers || converted.size() > 1;
    if (needs_auxiliary && exists_any(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    const auto name = swift(o.module_name);
    std::ostringstream output;
    output << "// swift-tools-version: 5.9\n"
           << "// Generated from CMake File API. Do not edit by hand.\n"
           << "import PackageDescription\n\n"
           << "let package = Package(\n"
           << "    name: " << name << ",\n"
           << "    products: [.library(name: " << name << ", targets: [" << name << "])],\n"
           << "    targets: [\n";
    bool first = true;
    for (const auto &[id, target] : converted) {
        if (!first) output << ",\n";
        first = false;
        output << "        .target(\n"
               << "            name: " << swift(target.name) << ",\n";
        if (!target.dependencies.empty())
            output << "            dependencies: [" << join(target.dependencies) << "],\n";
        output << "            path: \".\",\n"
               << "            sources: [" << join(target.sources) << "],\n"
               << "            publicHeadersPath: " << swift(target.headers.lexically_relative(root).generic_string()) << ",\n"
               << (target.cxx ? "            cxxSettings: [" : "            cSettings: [") << join(target.settings) << "],\n"
               << "            linkerSettings: [" << join(target.libraries) << "]\n"
               << "        )";
    }
    output << "\n    ]";
    if (uses_c99) output << ",\n    cLanguageStandard: .c99";
    if (!cxx_standard.empty()) output << ",\n    cxxLanguageStandard: ." << cxx_standard;
    output << "\n)\n";
    if (!needs_auxiliary) {
        create_file(manifest, output.str());
        return;
    }
    if (!fs::create_directory(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    try {
        if (generate_module) create_file(auxiliary / "module.modulemap", modulemap);
        if (export_headers) {
            fs::create_directory(header_root);
            for (const auto &[name, path] : exports) fs::copy_file(path, header_root / name);
        }
        for (const auto &[id, target] : converted) {
            if (id != selected_id) {
                fs::create_directory(target.headers);
                create_file(target.headers / "module.modulemap", "module " + target.name + " {}\n");
            }
        }
        create_file(manifest, output.str());
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(auxiliary, ignored);
        throw;
    }
}

void generate(Options options) {
    if (options.stage_dir.empty()) {
        convert(options);
        return;
    }
    const auto source = fs::canonical(options.project);
    if (!fs::is_directory(source) || !fs::is_regular_file(source / "CMakeLists.txt"))
        fail("Expected a CMake source directory.");
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto staged = fs::canonical(requested.parent_path()) / requested.filename();
    if (within(source, staged) || exists_any(staged))
        fail("--stage-dir must be a new directory outside the input project.");
    if (!fs::create_directory(staged)) fail("Cannot reserve the staging directory.");
    try {
        copy_checkout(source, staged);
        options.project = staged;
        convert(options);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(staged, ignored);
        throw;
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        std::cout << usage << '\n';
        return 0;
    }
    try {
        generate(parse(argc, argv));
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "cmake2spm: " << error.what() << '\n';
        return 1;
    }
}
