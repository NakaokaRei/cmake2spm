#include "artifactbundle.hpp"
#include "files.hpp"

#include <fstream>
#include <iostream>
#include <set>
#include <string_view>

#if defined(__linux__)
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <limits>
#include <linux/fs.h>
#include <nlohmann/json.hpp>
#include <regex>
#include <string>
#include <system_error>
#include <sys/syscall.h>
#include <unistd.h>
using Offset = std::uint64_t;
namespace fs = std::filesystem;

namespace {
using cmake2spm::fail;

std::string at(std::ifstream &file, Offset position, std::size_t count) {
    file.seekg(static_cast<std::streamoff>(position));
    std::string buffer(count, '\0');
    if (!file.read(buffer.data(), static_cast<std::streamsize>(count))) fail("incomplete archive");
    return buffer;
}

Offset decimal(std::string_view field) {
    while (!field.empty() && field.back() == ' ') field.remove_suffix(1);
    if (field.empty()) fail("missing archive size or name offset");
    Offset value = 0;
    for (const unsigned char c : field) {
        if (c < '0' || c > '9' || value > (std::numeric_limits<Offset>::max() - (c - '0')) / 10)
            fail("invalid archive number");
        value = value * 10 + (c - '0');
    }
    return value;
}

Offset le(std::string_view bytes, std::size_t field, std::size_t width) {
    Offset value = 0;
    for (std::size_t i = 0; i < width; ++i)
        value |= Offset(static_cast<unsigned char>(bytes.at(field + i))) << (8 * i);
    return value;
}

void verify_object(std::ifstream &file, Offset start, Offset size, Offset machine) {
    if (size < 64) fail("member is not a complete ELF64 object");
    const auto h = at(file, start, 64);
    if (h.substr(0, 4) != "\x7f" "ELF" || h[4] != 2 || h[5] != 1 || h[6] != 1 ||
        (h[7] != 0 && h[7] != 3) || le(h, 16, 2) != 1 || le(h, 20, 4) != 1 || le(h, 52, 2) != 64 ||
        le(h, 32, 8) != 0 || le(h, 56, 2) != 0)
        fail("member is not a little-endian ELF64 relocatable object");
    if (le(h, 18, 2) != machine) fail("archive member does not match the target architecture");
    const auto section = le(h, 40, 8), sections = le(h, 60, 2);
    if (section < 64 || section > size || le(h, 58, 2) != 64 || sections == 0 ||
        sections > (size - section) / 64 || le(h, 62, 2) >= sections)
        fail("unsupported or truncated ELF section table");
}

std::size_t verify(const fs::path &file_path, std::string_view triple) {
    const auto machine = triple == "x86_64-unknown-linux-gnu" ? 62u :
                         triple == "aarch64-unknown-linux-gnu" ? 183u : 0u;
    if (!machine) fail("expected an explicit supported GNU/Linux target triple");
    if (file_path != fs::canonical(file_path) || file_path.extension() != ".a" || !fs::is_regular_file(file_path))
        fail("expected an existing canonical .a file");
    const auto total = fs::file_size(file_path);
    if (total < 8 || total > static_cast<Offset>(std::numeric_limits<std::streamoff>::max()))
        fail("invalid archive size");
    std::ifstream file(file_path, std::ios::binary);
    if (at(file, 0, 8) != "!<arch>\n") fail("expected a regular GNU archive, not a thin archive");
    std::string long_names;
    std::size_t found = 0;
    bool index = false;
    for (Offset pos = 8; pos != total;) {
        if (total - pos < 60) fail("truncated archive member header");
        const auto h = at(file, pos, 60);
        if (h.substr(58) != "`\n") fail("invalid archive member trailer");
        std::string name = h.substr(0, 16);
        const auto last = name.find_last_not_of(' ');
        if (last == std::string::npos) fail("empty archive member name");
        name.resize(last + 1);
        const Offset len = decimal(std::string_view(h).substr(48, 10));
        pos += 60;
        if (len > total - pos) fail("truncated archive member");
        if (name == "/" || name == "/SYM64/") {
            if (found || index) fail("archive index must appear once before its members");
            index = true;
        } else if (name == "//") {
            if (found || !long_names.empty() || len == 0 || len > 1024 * 1024) fail("invalid GNU name table");
            long_names = at(file, pos, static_cast<std::size_t>(len));
        } else {
            if (name.front() == '/') {
                const auto offset = decimal(std::string_view(name).substr(1));
                if (offset >= long_names.size() || (offset && long_names.at(offset - 1) != '\n'))
                    fail("invalid GNU long name offset");
                const auto end = long_names.find("/\n", static_cast<std::size_t>(offset));
                if (end == std::string::npos) fail("unterminated GNU long name");
                name = long_names.substr(static_cast<std::size_t>(offset), end - static_cast<std::size_t>(offset));
            } else if (name.back() == '/') name.pop_back();
            if (name.empty() || name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.+-") != std::string::npos)
                fail("unsupported archive member name");
            verify_object(file, pos, len, machine);
            ++found;
        }
        pos += len;
        if (len % 2) {
            if (pos == total || at(file, pos, 1) != "\n") fail("invalid archive padding");
            ++pos;
        }
    }
    if (!found) fail("archive contains no objects");
    if (!index) fail("archive is missing a GNU symbol index");
    return found;
}
}

namespace {
struct Stage {
    fs::path path;
    explicit Stage(const fs::path &parent) {
        auto pattern = (parent / ".cmake2spm-artifact.XXXXXX").string();
        if (!mkdtemp(pattern.data())) throw std::system_error(errno, std::generic_category(), "stage artifact bundle");
        path = pattern;
    }
    ~Stage() { std::error_code ec; fs::remove_all(path, ec); }
};

std::string portable(std::string value) {
    if (value.empty() ||
        value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-/") != std::string::npos)
        fail("Nonportable header path.");
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {return std::tolower(c);});
    return value;
}

std::set<fs::path> header_files(const fs::path &headers, const std::string &module) {
    if (headers != fs::canonical(headers) || !fs::is_directory(headers))
        fail("expected a canonical public headers directory");
    std::set<fs::path> files;
    std::set<std::string> folded;
    for (const auto &entry : fs::recursive_directory_iterator(headers)) {
        if (entry.is_symlink()) fail("header directory contains a symlink");
        const auto rel = entry.path().lexically_relative(headers);
        if (!folded.insert(portable(rel.generic_string())).second) fail("case-insensitive header name collision");
        if (entry.is_directory()) continue;
        if (!entry.is_regular_file()) fail("header directory contains a nonregular file");
        const auto extension = rel.extension();
        if (rel != "module.modulemap" && extension != ".h" && extension != ".hpp" && extension != ".hh")
            fail("header directory contains an unexpected file");
        files.insert(rel);
    }
    if (!files.erase("module.modulemap") || files.empty()) fail("expected module.modulemap and headers");
    if (fs::file_size(headers / "module.modulemap") > 16 * 1024) fail("module map is too large");
    std::ifstream input(headers / "module.modulemap");
    const std::string bytes((std::istreambuf_iterator<char>(input)), {});
    const std::regex grammar("^[[:space:]]*module[[:space:]]+" + module +
        R"RX([[:space:]]*\{((?:[[:space:]]*header[[:space:]]+"[A-Za-z0-9_./-]+")+)[[:space:]]*export[[:space:]]+\*[[:space:]]*\}[[:space:]]*$)RX");
    std::smatch m;
    if (!std::regex_match(bytes, m, grammar)) fail("expected a module map with explicitly enumerated headers");
    const auto body = m[1].str();
    const std::regex include(R"RX(header[[:space:]]+"([^"]+)")RX");
    std::set<fs::path> declared;
    for (auto i = std::sregex_iterator(body.begin(), body.end(), include); i != std::sregex_iterator(); ++i)
        if (!declared.insert((*i)[1].str()).second) fail("duplicate module-map header");
    if (declared != files) fail("module map header list differs from supplied files");
    files.insert("module.modulemap");
    return files;
}

void pack(const fs::path &output, const std::string &triple, const fs::path &archive,
          const fs::path &headers, const std::string &version, const fs::path &license) {
    const auto module = output.stem().string();
    if (output.extension() != ".artifactbundle" ||
        !std::regex_match(module, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
        !std::regex_match(version, std::regex("(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)")))
        fail("expected a module-named .artifactbundle and a version like 1.0.0");
    const auto parent = output.parent_path();
    if (parent != fs::canonical(parent) || !fs::is_directory(parent) ||
        fs::symlink_status(output).type() != fs::file_type::not_found)
        fail("expected a new bundle path in an existing canonical directory");
    const auto relative_parent = parent.lexically_relative(headers);
    if (relative_parent.empty() || *relative_parent.begin() != "..")
        fail("output directory must not be within the input header root");
    const auto inputs = header_files(headers, module);
    if (!license.empty() && (license != fs::canonical(license) || !fs::is_regular_file(license)))
        fail("expected a canonical license file");
    (void)verify(archive, triple);
    Stage stage(parent);
    const auto pending = stage.path / output.filename();
    const auto include = pending / "include";
    fs::create_directories(include);
    for (const auto &file : inputs) {
        const auto destination = include / file;
        fs::create_directories(destination.parent_path());
        fs::copy_file(headers / file, destination);
    }
    fs::copy_file(archive, pending / "library.a");
    (void)verify(pending / "library.a", triple);
    if (!license.empty()) fs::copy_file(license, pending / "LICENSE");
    const nlohmann::json variant = {
        {"path", "library.a"}, {"supportedTriples", nlohmann::json::array({triple})},
        {"staticLibraryMetadata", {{"headerPaths", nlohmann::json::array({"include"})},
                                   {"moduleMapPath", "include/module.modulemap"}}}
    };
    const nlohmann::json manifest = {{"schemaVersion", "1.0"},
        {"artifacts", {{module, {{"type", "staticLibrary"}, {"version", version},
                                  {"variants", nlohmann::json::array({variant})}}}}}};
    {
        std::ofstream out(pending / "info.json");
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << manifest.dump(2) << '\n';
        out.close();
    }
    if (syscall(SYS_renameat2, AT_FDCWD, pending.c_str(), AT_FDCWD, output.c_str(), RENAME_NOREPLACE) != 0)
        throw std::system_error(errno, std::generic_category(), "publish artifact bundle without replacement");
}
}


#endif

void cmake2spm::require_native_linux_destination(const fs::path &build, const std::string &triple) {
    const std::string expected = triple.substr(0, triple.find('-'));
#if defined(__linux__) && defined(__x86_64__)
    const std::string arch = "x86_64";
#elif defined(__linux__) && defined(__aarch64__)
    const std::string arch = "aarch64";
#else
    const std::string arch;
#endif
    if (expected != arch)
        fail("--auto-artifactbundle requires a triple matching this Linux host architecture.");
    std::ifstream cache(build / "CMakeCache.txt");
    if (!cache) fail("Missing CMake cache for Linux archive destination.");
    for (std::string line; std::getline(cache, line);) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon >= equals || equals == std::string::npos || equals + 1 == line.size()) continue;
        const auto key = line.substr(0, colon);
        if (key == "CMAKE_TOOLCHAIN_FILE" || key == "CMAKE_SYSROOT" ||
            key == "CMAKE_SYSROOT_COMPILE" || key == "CMAKE_SYSROOT_LINK" ||
            key == "CMAKE_C_COMPILER_TARGET" || key == "CMAKE_CXX_COMPILER_TARGET")
            fail("--auto-artifactbundle does not support alternate compiler targets or sysroots.");
    }
    unsigned matches = 0;
    for (const auto &entry : fs::directory_iterator(build / "CMakeFiles")) {
        std::ifstream system(entry.path() / "CMakeSystem.cmake");
        if (!system) continue;
        std::set<std::string> settings;
        for (std::string line; std::getline(system, line);) settings.insert(line);
        if (!settings.count("set(CMAKE_SYSTEM_NAME \"Linux\")") ||
            !settings.count("set(CMAKE_SYSTEM_PROCESSOR \"" + arch + "\")") ||
            !settings.count("set(CMAKE_CROSSCOMPILING \"FALSE\")"))
            fail("--auto-artifactbundle requires a native Linux CMake destination.");
        ++matches;
    }
    if (matches != 1) fail("Expected one evaluated CMake Linux system file.");
}


void cmake2spm::pack_static_artifactbundle(const fs::path &output, const std::string &triple,
                                           const fs::path &archive, const fs::path &headers,
                                           const std::string &version, const fs::path &license) {
#if defined(__linux__)
    pack(output, triple, archive, headers, version, license);
#else
    (void)output; (void)triple; (void)archive; (void)headers; (void)version; (void)license;
    fail("Artifact bundle creation currently requires Linux.");
#endif
}

int cmake2spm::run_artifactbundle_command(int argc, char **argv) {
    constexpr std::string_view usage =
        "Usage: cmake2spm artifactbundle --create OUTPUT.artifactbundle TRIPLE ARCHIVE.a HEADERS VERSION [LICENSE]";
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage << '\n';
        return 0;
    }
    if ((argc != 7 && argc != 8) || std::string_view(argv[1]) != "--create")
        fail(std::string(usage));
    const auto path = [&](int i) { return fs::absolute(argv[i]).lexically_normal(); };
    // The target triple is a declaration: the ELF headers cannot identify libc compatibility.
    pack_static_artifactbundle(path(2), argv[3], path(4), path(5), argv[6], argc == 8 ? path(7) : fs::path());
    std::cout << path(2).generic_string() << '\n';
    return 0;
}
