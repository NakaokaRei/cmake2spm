#include "compiler_metadata.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <algorithm>
#include <fstream>
#include <regex>

namespace cmake2spm {

std::optional<std::string> read_implicit_cxx_dialect(const fs::path &build) {
    // When a project's required feature is already satisfied by the compiler
    // default, CMake omits languageStandard and the -std flag. Use the
    // compiler identification CMake produced during this same configure.
    // Never assume an ISO or GNU dialect from the host compiler's name.
    try {
        const auto reply = build / ".cmake/api/v1/reply";
        const auto index = read_file_api_index(reply);
        const auto &version = index.at("cmake").at("version").at("string").get_ref<const std::string &>();
        if (!std::regex_match(version, std::regex("[0-9][A-Za-z0-9.+-]*")))
            return std::nullopt;
        const auto model = read_reply(reply_file(reply, index.at("reply").at("toolchains-v1")));
        if (model.at("version").at("major") != 1) return std::nullopt;
        const Json *compiler = nullptr;
        for (const auto &toolchain : model.at("toolchains")) {
            if (toolchain.value("language", "") != "CXX") continue;
            if (compiler) return std::nullopt;
            compiler = &toolchain.at("compiler");
        }
        if (!compiler) return std::nullopt;
        const auto id = compiler->value("id", "");
        if (id != "GNU" && id != "Clang" && id != "AppleClang") return std::nullopt;
        const fs::path path(compiler->value("path", ""));
        if (!path.is_absolute() || !fs::is_regular_file(path)) return std::nullopt;
        const auto report = build / "CMakeFiles" / version / "CMakeCXXCompiler.cmake";
        if (report != fs::weakly_canonical(report) || !fs::is_regular_file(report) ||
            fs::file_size(report) > 256 * 1024) return std::nullopt;
        std::ifstream input(report);
        std::map<std::string, std::string> values;
        const std::regex row(R"SET(^set\((CMAKE_CXX_(?:COMPILER|COMPILER_ID|COMPILER_VERSION|COMPILER_ARG1|COMPILER_WRAPPER|STANDARD_COMPUTED_DEFAULT|EXTENSIONS_COMPUTED_DEFAULT)) "([^"]*)"\)$)SET");
        const std::set<std::string> required{"CMAKE_CXX_COMPILER", "CMAKE_CXX_COMPILER_ID",
            "CMAKE_CXX_COMPILER_VERSION", "CMAKE_CXX_COMPILER_ARG1",
            "CMAKE_CXX_STANDARD_COMPUTED_DEFAULT", "CMAKE_CXX_EXTENSIONS_COMPUTED_DEFAULT"};
        for (std::string line; std::getline(input, line);) {
            std::smatch match;
            if (std::regex_match(line, match, row) &&
                !values.emplace(match[1].str(), match[2].str()).second)
                return std::nullopt;
        }
        if (input.bad() || !std::all_of(required.begin(), required.end(),
                [&](const auto &key) { return values.count(key) != 0; }) ||
            values.at("CMAKE_CXX_COMPILER") != path.string() ||
            values.at("CMAKE_CXX_COMPILER_ID") != id ||
            values.at("CMAKE_CXX_COMPILER_VERSION") != compiler->value("version", "") ||
            values.at("CMAKE_CXX_COMPILER_VERSION").empty() ||
            !values.at("CMAKE_CXX_COMPILER_ARG1").empty() ||
            !values["CMAKE_CXX_COMPILER_WRAPPER"].empty())
            return std::nullopt;
        const auto standard = values.at("CMAKE_CXX_STANDARD_COMPUTED_DEFAULT");
        const auto extensions = values.at("CMAKE_CXX_EXTENSIONS_COMPUTED_DEFAULT");
        if ((standard != "11" && standard != "14" && standard != "17" && standard != "20") ||
            (extensions != "ON" && extensions != "OFF"))
            return std::nullopt;
        return (extensions == "ON" ? "gnucxx" : "cxx") + standard;
    } catch (const std::exception &) {
        // Missing or inconsistent compiler evidence is never a guess.
        return std::nullopt;
    }
}

bool read_native_implicit_cxx_math(const fs::path &build) {
#if !defined(__linux__) || (!defined(__x86_64__) && !defined(__aarch64__))
    // Darwin's C++ toolchain supplies its math functions through libSystem;
    // there is no Linux libm translation to perform on this host.
    (void)build;
    return false;
#else
    const std::string arch =
#if defined(__x86_64__)
        "x86_64";
#else
        "aarch64";
#endif
    const auto reject = [] {
        fail("--preserve-native-link-libraries requires an ordinary native GNU/Linux C++ toolchain with verified system libm.");
    };
    const auto reply = build / ".cmake/api/v1/reply";
    const auto index = read_file_api_index(reply);
    const auto version = index.at("cmake").at("version").at("string").get<std::string>();
    if (!std::regex_match(version, std::regex("[0-9][A-Za-z0-9.+-]*"))) reject();
    const auto toolchains = read_reply(reply_file(reply, index.at("reply").at("toolchains-v1")));
    if (toolchains.at("version").at("major") != 1) reject();
    const Json *compiler = nullptr;
    for (const auto &toolchain : toolchains.at("toolchains")) {
        if (toolchain.value("language", "") != "CXX") continue;
        if (compiler) reject();
        compiler = &toolchain.at("compiler");
    }
    if (!compiler) return false; // A C-only configure has no C++ driver dependency.
    if (compiler->value("id", "") != "GNU" && compiler->value("id", "") != "Clang") reject();
    if (!fs::path(compiler->value("path", "")).is_absolute() ||
        !fs::is_regular_file(fs::path(compiler->value("path", ""))) || compiler->value("version", "").empty())
        reject();

    const auto system_report = build / "CMakeFiles" / version / "CMakeSystem.cmake";
    if (system_report != fs::weakly_canonical(system_report) || !fs::is_regular_file(system_report) ||
        fs::file_size(system_report) > 64 * 1024) reject();
    std::ifstream system(system_report);
    std::set<std::string> settings;
    for (std::string line; std::getline(system, line);) settings.insert(line);
    if (system.bad() || !settings.count("set(CMAKE_SYSTEM_NAME \"Linux\")") ||
        !settings.count("set(CMAKE_SYSTEM_PROCESSOR \"" + arch + "\")") ||
        !settings.count("set(CMAKE_CROSSCOMPILING \"FALSE\")")) reject();
    std::ifstream cache(build / "CMakeCache.txt");
    if (!cache) reject();
    for (std::string line; std::getline(cache, line);) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon >= equals || equals == std::string::npos || equals + 1 == line.size()) continue;
        const auto key = line.substr(0, colon);
        if (key == "CMAKE_TOOLCHAIN_FILE" || key == "CMAKE_SYSROOT" ||
            key == "CMAKE_SYSROOT_COMPILE" || key == "CMAKE_SYSROOT_LINK" ||
            key == "CMAKE_C_COMPILER_TARGET" || key == "CMAKE_CXX_COMPILER_TARGET")
            reject();
    }
    if (cache.bad()) reject();

    const auto &implicit = compiler->at("implicit");
    const auto links = implicit.at("linkLibraries");
    if (!links.is_array()) reject();
    // CMake's C++ link driver supplies these libraries without target_link_libraries.
    // SwiftPM already handles the C++ runtime; initially preserve only the
    // native, independently needed math library, not arbitrary implicit libraries.
    if (std::find(links.begin(), links.end(), Json("m")) == links.end()) return false;
    const auto &directories = implicit.at("linkDirectories");
    if (!directories.is_array()) reject();
    const auto lib = fs::canonical("/usr/lib");
    const auto multiarch = lib / (arch + "-linux-gnu");
    for (const auto &entry : directories) {
        const fs::path directory(entry.get<std::string>());
        if (!directory.is_absolute() || !fs::is_directory(directory)) reject();
        if (!exists_any(directory / "libm.so") && !exists_any(directory / "libm.a")) continue;
        // Respect the evaluated search order. Never substitute the native
        // library when a custom or static-only libm would have been selected.
        const auto selected = directory / "libm.so";
        if (!fs::is_regular_file(selected)) reject();
        const auto actual = fs::canonical(selected);
        if ((actual.parent_path() != lib && actual.parent_path() != multiarch) ||
            (actual.filename() != "libm.so" && actual.filename().string().rfind("libm.so.", 0) != 0))
            reject();
        return true;
    }
    reject();
    return false;
#endif
}

} // namespace cmake2spm
