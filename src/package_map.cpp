#include "package_map.hpp"
#include "files.hpp"
#include "cmake.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sys/utsname.h>

namespace cmake2spm {
namespace {

std::string package_identity(const std::string &url) {
    static const std::regex https(R"(https://[A-Za-z0-9.-]+(/[A-Za-z0-9._~-]+)+)");
    static const std::regex file(R"(file://(/[A-Za-z0-9._~-]+)+)");
    if (!std::regex_match(url, https) && !std::regex_match(url, file))
        fail("--package-map requires a simple HTTPS Git URL or an absolute file:// Git URL.");
    auto name = url.substr(url.rfind('/') + 1);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".git") == 0) name.resize(name.size() - 4);
    if (!std::regex_match(name, std::regex("[A-Za-z0-9][A-Za-z0-9_-]*")))
        fail("--package-map needs a URL ending in an unambiguous Git package name.");
    for (auto &c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}

} // namespace

std::string macos_binary_architecture(const fs::path &build) {
    std::ifstream cache(build / "CMakeCache.txt");
    if (!cache) fail("Missing CMake cache for XCFramework destination.");
    std::map<std::string, std::string> values;
    std::string line;
    while (std::getline(cache, line)) {
        if (line.empty() || line[0] == '#' || line[0] == '/') continue;
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon < equals && equals != std::string::npos)
            values[line.substr(0, colon)] = line.substr(equals + 1);
    }
    const auto sysroot = fs::path(values["CMAKE_OSX_SYSROOT"]).filename().string();
    if ((!sysroot.empty() && sysroot != "macosx" &&
         !std::regex_match(sysroot, std::regex("MacOSX([0-9.]+)?[.]sdk"))) ||
        (!values["CMAKE_SYSTEM_NAME"].empty() && values["CMAKE_SYSTEM_NAME"] != "Darwin") ||
        !values["CMAKE_TOOLCHAIN_FILE"].empty() || !values["CMAKE_C_COMPILER_TARGET"].empty() ||
        !values["CMAKE_CXX_COMPILER_TARGET"].empty())
        fail("XCFramework mappings currently require the standard macOS destination.");
    auto architecture = values["CMAKE_OSX_ARCHITECTURES"];
#if defined(__APPLE__)
    if (architecture.empty()) {
        struct utsname host {};
        if (uname(&host) != 0) os_error("uname");
        architecture = host.machine;
    }
#endif
    if (architecture != "arm64" && architecture != "x86_64")
        fail("XCFramework mappings require one macOS architecture (arm64 or x86_64).");
    return architecture;
}

BinarySlice read_macos_binary_slice(const fs::path &bundle, const std::string &architecture) {
    const auto plist = read_plist_json(bundle / "Info.plist");
    const auto &libraries = plist.at("AvailableLibraries");
    if (!libraries.is_array()) fail("Invalid XCFramework AvailableLibraries.");
    BinarySlice selected;
    const auto is_basename = [](const std::string &name) {
        return !name.empty() && name != "." && name != ".." && fs::path(name).filename() == name;
    };
    for (const auto &slice : libraries) {
        if (slice.at("SupportedPlatform") != "macos" || slice.contains("SupportedPlatformVariant")) continue;
        const auto &architectures = slice.at("SupportedArchitectures");
        if (!architectures.is_array()) fail("Invalid XCFramework SupportedArchitectures.");
        if (std::find(architectures.begin(), architectures.end(), architecture) == architectures.end()) continue;
        if (!selected.archive.empty()) fail("Ambiguous macOS XCFramework slice for " + architecture);
        const auto id = slice.at("LibraryIdentifier").get<std::string>();
        const auto library = slice.at("LibraryPath").get<std::string>();
        const auto headers = slice.value("HeadersPath", "");
        if (!is_basename(id) || !is_basename(library) || (!headers.empty() && !is_basename(headers)))
            fail("XCFramework slice paths must be basenames.");
        selected.archive = bundle / id / library;
        if (!headers.empty()) selected.headers = bundle / id / headers;
    }
    if (selected.archive.empty()) fail("Missing macOS XCFramework slice for " + architecture);
    return selected;
}

PackageMappings read_package_map(const fs::path &path) {
    if (path.empty()) return {};
    if (!fs::is_regular_file(path) || fs::file_size(path) > 32 * 1024)
        fail("--package-map requires a regular JSON file of at most 32 KiB.");
    std::ifstream input(path);
    if (!input) fail("Cannot open --package-map file.");
    using Json = nlohmann::json;
    std::map<int, std::set<std::string>> keys;
    const auto map = Json::parse(input, [&](int depth, Json::parse_event_t event, Json &value) {
        if (event == Json::parse_event_t::object_start) keys[depth + 1].clear();
        if (event == Json::parse_event_t::key && !keys[depth].insert(value.get<std::string>()).second)
            fail("Duplicate key in --package-map JSON.");
        return true;
    }, false);
    if (!map.is_object() || map.empty())
        fail("--package-map must be a nonempty JSON object mapping CMake targets.");
    PackageMappings mappings;
    for (auto entry = map.begin(); entry != map.end(); ++entry) {
        const auto name = entry.key();
        const bool raw_archive = name.rfind("file:", 0) == 0;
        if (raw_archive) {
            const fs::path archive = name.substr(5);
            if (archive.extension() != ".a" || !entry->is_object() || !entry->contains("binaryTarget"))
                fail("file: mapping keys require an archive path and a binaryTarget.");
            for (const auto &part : archive.relative_path())
                if (part.empty() || part == "." || part == ".." ||
                    !std::regex_match(part.string(), std::regex("[A-Za-z0-9_. -]+")))
                    fail("file: mapping keys require canonical archive paths.");
        }
        if (!raw_archive && !std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+(::[A-Za-z0-9_.+-]+)*")))
            fail("--package-map requires a valid CMake imported target name.");
        if (entry->is_object() && entry->contains("binaryTarget")) {
            const auto &binary = entry->at("binaryTarget");
            if (entry->size() != 1 || !binary.is_object() ||
                !binary.contains("path") || !binary.at("path").is_string())
                fail("--package-map binaryTarget requires a relative XCFramework path.");
            const fs::path bundle = binary.at("path").get<std::string>();
            const auto module = bundle.stem().string();
            if (bundle.is_absolute() || bundle.extension() != ".xcframework" ||
                !std::regex_match(module, std::regex("[A-Za-z][A-Za-z0-9_]*")))
                fail("--package-map requires a relative XCFramework with a valid module name.");
            for (const auto &component : bundle)
                if (component == "." || component == ".." || component.empty() ||
                    !std::regex_match(component.string(), std::regex("[A-Za-z0-9_. -]+")))
                    fail("--package-map binaryTarget path must stay inside the package.");
            BinaryMapping mapping{module, bundle, {}, {}, {}};
            if (binary.size() != 1) {
                if (binary.size() != 4 || !binary.contains("url") || !binary.at("url").is_string() ||
                    !binary.contains("checksum") || !binary.at("checksum").is_string() ||
                    !binary.contains("verificationZip") || !binary.at("verificationZip").is_string())
                    fail("A remote binaryTarget requires path, url, checksum and verificationZip.");
                mapping.url = binary.at("url").get<std::string>();
                mapping.checksum = binary.at("checksum").get<std::string>();
                const fs::path zip = binary.at("verificationZip").get<std::string>();
                if (!std::regex_match(mapping.url, std::regex(R"(https://[A-Za-z0-9.-]+(/[A-Za-z0-9._~-]+)*(/[A-Za-z0-9._~-]+[.]zip))")) ||
                    !std::regex_match(mapping.checksum, std::regex("[0-9a-f]{64}")))
                    fail("A remote binaryTarget requires a simple HTTPS ZIP URL and a lowercase SHA256 checksum.");
                if (zip.empty() || zip.extension() != ".zip")
                    fail("verificationZip must name a ZIP file.");
                const auto candidate = fs::absolute(path.parent_path() / zip).lexically_normal();
                if (candidate != fs::weakly_canonical(candidate) || !fs::is_regular_file(candidate))
                    fail("verificationZip must be an existing regular file with no symlink components.");
                mapping.verification_zip = candidate;
            }
            mappings.binaries.emplace(name, std::move(mapping));
            continue;
        }
        if (mappings.package) fail("--package-map supports at most one Git package mapping.");
        if (!entry->is_object() || entry->size() != 3 || !entry->contains("url") ||
            !entry->contains("version") || !entry->contains("product") ||
            !entry->at("url").is_string() || !entry->at("version").is_string() || !entry->at("product").is_string())
            fail("--package-map requires string fields url, version, and product.");
        PackageMapping result{name, entry->at("url"), entry->at("version"), entry->at("product"), {}};
        if (!std::regex_match(result.version, std::regex("(0|[1-9][0-9]{0,8})(\\.(0|[1-9][0-9]{0,8})){2}")))
            fail("--package-map requires an exact MAJOR.MINOR.PATCH version.");
        if (!std::regex_match(result.product, std::regex("[A-Za-z0-9][A-Za-z0-9_+.-]*")))
            fail("--package-map requires a simple SwiftPM product name.");
        result.identity = package_identity(result.url);
        mappings.package = std::move(result);
    }
    return mappings;
}

} // namespace cmake2spm
