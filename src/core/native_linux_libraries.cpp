#include "native_linux_libraries.hpp"
#include "files.hpp"

#include <algorithm>
#include <fstream>
#include <regex>
#if defined(__linux__)
#include <features.h>
#endif

namespace cmake2spm {
namespace {

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
bool regular(const fs::path &path) {
    return fs::is_regular_file(path) && path == fs::canonical(path);
}

std::optional<Json> native_compile_driver(const fs::path &build, const std::string &language) {
    const std::string arch =
#if defined(__x86_64__)
        "x86_64";
#else
        "aarch64";
#endif
    if (language != "C" && language != "CXX") return {};
    const auto reply = build / ".cmake/api/v1/reply";
    std::optional<fs::path> index;
    for (const auto &item : fs::directory_iterator(reply)) {
        if (item.path().filename().string().rfind("index-",0) != 0 || item.path().extension() != ".json") continue;
        if (index || !regular(item.path())) return {};
        index = item.path();
    }
    if (!index) return {};
    const auto model = read_reply(*index);
    const auto version = model.at("cmake").at("version").at("string").get<std::string>();
    if (!std::regex_match(version,std::regex("[0-9][A-Za-z0-9.+-]*"))) return {};
    const auto system_report = build / "CMakeFiles" / version / "CMakeSystem.cmake";
    if (!regular(system_report) || fs::file_size(system_report) > 64 * 1024) return {};
    const std::map<std::string,std::string> required{
        {"CMAKE_HOST_SYSTEM_NAME","Linux"},{"CMAKE_HOST_SYSTEM_PROCESSOR",arch},
        {"CMAKE_SYSTEM_NAME","Linux"},{"CMAKE_SYSTEM_PROCESSOR",arch},{"CMAKE_CROSSCOMPILING","FALSE"}};
    std::map<std::string,std::string> actual;
    std::ifstream system(system_report);
    for (std::string line; std::getline(system,line);)
        for (const auto &[key,value] : required) {
            if (line.rfind("set(" + key + " ",0) != 0) continue;
            if (line != "set(" + key + " \"" + value + "\")" || !actual.emplace(key,value).second) return {};
        }
    if (system.bad() || actual != required) return {};
    const auto cache_path = build / "CMakeCache.txt";
    if (!regular(cache_path) || fs::file_size(cache_path) > 2 * 1024 * 1024) return {};
    static const std::set<std::string> forbidden{
        "CMAKE_TOOLCHAIN_FILE","CMAKE_SYSROOT","CMAKE_SYSROOT_COMPILE","CMAKE_SYSROOT_LINK",
        "CMAKE_C_COMPILER_TARGET","CMAKE_CXX_COMPILER_TARGET","CMAKE_C_COMPILER_EXTERNAL_TOOLCHAIN",
        "CMAKE_CXX_COMPILER_EXTERNAL_TOOLCHAIN"};
    std::ifstream cache(cache_path);
    for (std::string line; std::getline(cache,line);) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon >= equals || equals == std::string::npos || equals + 1 == line.size()) continue;
        if (forbidden.count(line.substr(0,colon))) return {};
    }
    if (cache.bad()) return {};
    const auto toolchains = read_reply(reply_file(reply,model.at("reply").at("toolchains-v1")));
    if (toolchains.at("version").at("major") != 1) return {};
    std::optional<Json> compiler;
    for (const auto &toolchain : toolchains.at("toolchains")) {
        if (toolchain.at("language") != language) continue;
        if (compiler) return {};
        compiler = toolchain.at("compiler");
    }
    if (!compiler || (compiler->value("id","") != "GNU" && compiler->value("id","") != "Clang") ||
        compiler->value("version","").empty()) return {};
    const fs::path path(compiler->value("path",""));
    if (!path.is_absolute() || !fs::is_regular_file(path)) return {};
    return compiler;
}

bool native_library_file(const Json &compiler, const std::string &name) {
    const std::string arch =
#if defined(__x86_64__)
        "x86_64";
#else
        "aarch64";
#endif
    const auto lib = fs::canonical("/usr/lib"), multiarch = lib / (arch + "-linux-gnu");
    const auto &directories = compiler.at("implicit").at("linkDirectories");
    if (!directories.is_array()) return false;
    for (const auto &value : directories) {
        const fs::path directory(value.get<std::string>());
        if (!directory.is_absolute() || !fs::is_directory(directory)) return false;
        // Match the evaluated driver search order, including the GNU
        // compatibility archives used by recent glibc releases.
        for (const auto *suffix : {".so",".a"}) {
            const auto filename = "lib" + name + suffix;
            const auto candidate = directory / filename;
            if (!exists_any(candidate)) continue;
            if (!fs::is_regular_file(candidate) || (fs::canonical(directory) != lib && fs::canonical(directory) != multiarch)) return false;
            const auto selected = fs::canonical(candidate);
            if (selected.parent_path() != lib && selected.parent_path() != multiarch) return false;
            if (selected.filename() != filename &&
                (std::string_view(suffix) != ".so" || selected.filename().string().rfind(filename + ".",0) != 0)) return false;
            if (std::string_view(suffix) == ".a") {
                std::ifstream stream(selected,std::ios::binary);
                char magic[8]{};
                if (!stream.read(magic,8) || std::string(magic,8) != "!<arch>\n") return false;
            }
            return true;
        }
    }
    return false;
}
#endif

} // namespace

bool verified_linux_system_link(const Json &target, const Json &link, const fs::path &build) {
#if !defined(__linux__) || (!defined(__x86_64__) && !defined(__aarch64__))
    (void)target; (void)link; (void)build;
    return false;
#else
    try {
        const auto fragment = link.value("fragment","");
        const auto name = fragment == "-lpthread" ? "pthread" : fragment == "-lrt" ? "rt" : fragment == "-lm" ? "m" : fragment;
        if ((name != "pthread" && name != "rt" && name != "m") || target.value("type","") != "STATIC_LIBRARY" ||
            target.value("imported",false) || link.contains("id") || link.contains("targetId") || !is_direct_link(target,link))
            return false;
        const auto &groups = target.at("compileGroups");
        if (groups.size() != 1 || populated(target,"link")) return false;
        for (const auto *key : {"linkDirectories","interfaceLinkDirectories","linkOptions","interfaceLinkOptions"})
            if (populated(target,key)) return false;
        for (const auto *key : {"linkLibraries","interfaceLinkLibraries"}) {
            const auto &links = target.at(key);
            if (std::count(links.begin(),links.end(),link) != 1) return false;
            for (const auto &item : links) {
                const auto value = item.value("fragment","");
                if (value.rfind("-L",0) == 0 || value.rfind("-Wl,",0) == 0 || value.rfind("-B",0) == 0) return false;
            }
        }
        const auto compiler = native_compile_driver(build,groups.at(0).at("language").get<std::string>());
        return compiler && native_library_file(*compiler,name);
    } catch (const std::exception &) {
        return false;
    }
#endif
}

bool verified_linux_libc_threads_probe(const fs::path &build, const fs::path &builtin,
                                       const std::string &language) {
#if !defined(__linux__) || (!defined(__x86_64__) && !defined(__aarch64__)) || !defined(__GLIBC__)
    (void)build; (void)builtin; (void)language;
    return false;
#else
#if !__GLIBC_PREREQ(2,34)
    return false;
#endif
    try {
        const auto compiler = native_compile_driver(build, language);
        if (!compiler || !native_library_file(*compiler, "c")) return false;
        const auto &links = compiler->at("implicit").at("linkLibraries");
        if (!links.is_array() || std::count(links.begin(), links.end(), Json("c")) != 1 ||
            std::find(links.begin(), links.end(), Json("pthread")) != links.end()) return false;
        const auto driver = compiler->at("path").get<std::string>();
        const auto cache_path = build / "CMakeCache.txt";
        std::ifstream cache(cache_path);
        std::size_t found = 0;
        for (std::string line; std::getline(cache,line);) {
            if (line.rfind("CMAKE_HAVE_LIBC_PTHREAD:",0) == 0 &&
                (line != "CMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1" || ++found != 1)) return false;
            if (line.rfind("CMAKE_TRY_COMPILE_TARGET_TYPE:",0) == 0 &&
                line.substr(line.find('=') + 1) != "EXECUTABLE") return false;
        }
        if (!cache.eof() || found != 1) return false;
        const auto log = build / "CMakeFiles/CMakeConfigureLog.yaml";
        if (!regular(log) || fs::file_size(log) > 8 * 1024 * 1024 || !regular(builtin)) return false;
        std::ifstream input(log);
        // Match one actual CMake try_compile event, not a preseeded cache
        // variable. Recognize only the ordinary executable link command
        // emitted by Ninja or Unix Makefiles; additional flags or libraries
        // require their own translation proof.
        std::vector<std::string> lines;
        std::size_t proven = 0;
        const auto verify_event = [&]() {
            const auto has = [&](const std::string &line) {
                return std::count(lines.begin(), lines.end(), line) == 1;
            };
            const auto mentions = std::count(lines.begin(), lines.end(), "      variable: \"CMAKE_HAVE_LIBC_PTHREAD\"");
            if (!mentions) return true;
            if (mentions != 1) return false;
            if (++proven != 1 || !has("    kind: \"try_compile-v1\"") ||
                !has("      - \"Performing Test CMAKE_HAVE_LIBC_PTHREAD\"") ||
                !has("      cached: true") || !has("      exitCode: 0")) return false;
            const auto prefix = "      - \"" + builtin.generic_string() + ":";
            const std::string check = language == "C" ? " (check_c_source_compiles)\"" : " (check_cxx_source_compiles)\"";
            bool source_check = false, libc_check = false;
            std::size_t executable_links = 0;
            for (const auto &line : lines) {
                if (line.rfind(prefix,0) == 0) {
                    const auto suffix = line.find(' ',prefix.size());
                    if (suffix == std::string::npos ||
                        !std::regex_match(line.substr(prefix.size(), suffix - prefix.size()), std::regex("[0-9]+"))) return false;
                    const auto call = line.substr(suffix);
                    if (call == check) source_check = true;
                    if (call == " (_threads_check_libc)\"") libc_check = true;
                }
                if (line.rfind("        ",0) != 0 || line.find(" -o cmTC_") == std::string::npos) continue;
                auto tokens = split_flags(line);
                const bool ninja = tokens.size() == 9 && tokens[0] == "[2/2]" &&
                    tokens[1] == ":" && tokens[2] == "&&" && tokens[7] == "&&" && tokens[8] == ":";
                if (ninja) tokens = Strings(tokens.begin()+3,tokens.begin()+7);
                if (tokens.size() != 4 || tokens[0] != driver || tokens[2] != "-o" ||
                    !std::regex_match(tokens[3], std::regex("cmTC_[0-9a-f]+"))) return false;
                const auto object = "CMakeFiles/" + tokens[3] + ".dir/src." + (language == "C" ? "c" : "cxx") + ".o";
                if (tokens[1] != object || ++executable_links != 1) return false;
            }
            return source_check && libc_check && executable_links == 1;
        };
        for (std::string line; std::getline(input,line);) {
            if (line == "  -") {
                if (!verify_event()) return false;
                lines.clear();
            } else lines.push_back(line);
        }
        return input.eof() && verify_event() && proven == 1;
    } catch (const std::exception &) {
        return false;
    }
#endif
}

} // namespace cmake2spm
