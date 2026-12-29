#include "package_map.hpp"
#include "files.hpp"
#include "cmake.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>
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


using Offset = std::uintmax_t;


std::string read_at(std::ifstream& stream, Offset pos, std::size_t size) {
    std::string result(size, '\0');
    if (!stream.seekg(static_cast<std::streamoff>(pos)) ||
        (size && !stream.read(result.data(), static_cast<std::streamsize>(size))))
        fail("truncated archive");
    return result;
}

Offset unsigned_field(std::string_view value) {
    while (!value.empty() && value.back() == ' ') value.remove_suffix(1);
    Offset number = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end) fail("invalid numeric archive field");
    return number;
}

std::uint32_t field32(const std::string& s, std::size_t at) {
    std::uint32_t r = 0;
    for (unsigned idx = 0; idx < 4; ++idx)
        r |= std::uint32_t(static_cast<unsigned char>(s.at(at+idx))) << (8*idx);
    return r;
}

struct ObjectBuildVersion { std::uint32_t platform, minimum; };

ObjectBuildVersion object_build_version(std::ifstream& stream, Offset at, Offset size, const std::string& member) {
    const auto reject = [&](const char* why) { fail(member + ": " + why); };
    if (size < 32) reject("truncated Mach-O header");
    auto h = read_at(stream, at, 32);
    if (field32(h, 0) != 0xfeedfacf || field32(h, 12) != 1)
        reject("expected a little-endian 64-bit Mach-O object");
    if (field32(h, 4) != 0x0100000c || (field32(h, 8) & 0x00ffffff) != 0)
        reject("expected standard arm64 architecture");
    const Offset end = field32(h, 20);
    const auto count = field32(h, 16);
    if (end > size - 32 || count > end / 8) reject("invalid load command table");
    Offset cursor = 0;
    unsigned modern = 0;
    ObjectBuildVersion build{};
    for (std::uint32_t i = 0; i < count; ++i) {
        if (end - cursor < 8) reject("truncated load command");
        const auto header = read_at(stream, at + 32 + cursor, 8);
        const auto kind = field32(header, 0);
        const Offset bytes = field32(header, 4);
        if (bytes < 8 || bytes % 8 || bytes > end - cursor) reject("invalid load command size");
        if (kind == 0x32) {
            if (++modern != 1 || bytes < 24) reject("ambiguous LC_BUILD_VERSION");
            const auto version = read_at(stream, at + 32 + cursor, 24);
            if (Offset(field32(version, 20)) * 8 + 24 != bytes) reject("invalid LC_BUILD_VERSION tool table");
            build = {field32(version, 8), field32(version, 12)};
        }
        if (kind == 0x24 || kind == 0x25 || kind == 0x2f || kind == 0x30)
            reject("legacy deployment record is not supported");
        cursor += bytes;
    }
    if (cursor != end || modern != 1) reject("missing or incomplete LC_BUILD_VERSION");
    if (build.platform != 1 && build.platform != 2 && build.platform != 7) reject("unsupported Mach-O platform");
    return build;
}

std::uint32_t archive_platform(const fs::path& path, std::optional<std::uint32_t> expected = {},
                               std::optional<std::uint32_t> deployment_ceiling = {}) {
    if (path.extension() != ".a" || !fs::is_regular_file(path) || path != fs::weakly_canonical(path))
        fail("Expected a canonical thin static archive.");
    const Offset size = std::filesystem::file_size(path);
    if (size > static_cast<Offset>(std::numeric_limits<std::streamoff>::max()))
        fail("archive is too large");
    std::ifstream stream(path, std::ios::binary);
    if (size < 8 || read_at(stream, 0, 8) != "!<arch>\n")
        fail("expected a regular, single-architecture Darwin archive");
    std::size_t objects = 0;
    std::uint32_t platform = 0;
    for (Offset pos = 8; pos < size;) {
        if (size - pos < 60) fail("truncated archive member header");
        const auto header = read_at(stream, pos, 60);
        if (header.substr(58) != "`\n") fail("invalid archive member header");
        auto name = header.substr(0, 16);
        name.resize(name.find_last_not_of(' ') + 1);
        const Offset member_size = unsigned_field(std::string_view(header).substr(48,10));
        pos += 60;
        if (member_size > size - pos) fail("truncated archive member");
        Offset skip = 0;
        if (name.compare(0, 3, "#1/") == 0) {
            skip = unsigned_field(std::string_view(name).substr(3));
            if (!skip || skip > member_size || skip > 1024) fail("invalid extended archive member name length");
            name = read_at(stream, pos, static_cast<std::size_t>(skip));
            const auto nul = name.find('\0');
            if (nul != std::string::npos) {
                if (name.find_first_not_of('\0', nul) != std::string::npos) fail("invalid archive member name");
                name.resize(nul);
            }
        } else {
            if (!name.empty() && name.back() == '/') name.pop_back();
        }
        if (name.empty() || name.find('/') != std::string::npos ||
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.- ") != std::string::npos)
            fail("unsupported archive member name");
        const bool index = name == "__.SYMDEF" || name == "__.SYMDEF SORTED" ||
                           name == "__.SYMDEF_64" || name == "__.SYMDEF_64 SORTED";
        if (index && objects) fail("Darwin symbol index must precede objects");
        if (!index) {
            const auto current = object_build_version(stream, pos + skip, member_size - skip, name);
            if (expected && current.platform != *expected)
                fail(name + ": Mach-O platform does not match the requested destination");
            if (deployment_ceiling && (!current.minimum || current.minimum > *deployment_ceiling))
                fail(name + ": Mach-O deployment target exceeds or does not declare the requested minimum");
            if (objects && current.platform != platform)
                fail(name + ": archive contains mixed Mach-O platforms");
            platform = current.platform;
            ++objects;
        }
        pos += member_size;
        if (member_size % 2) {
            if (pos == size || read_at(stream, pos, 1) != "\n") fail("invalid archive member padding");
            ++pos;
        }
    }
    if (!objects) fail("archive has no Mach-O objects");
    return platform;
}
std::optional<std::uint32_t> apple_deployment_ceiling(const std::string &deployment_minimum) {
    std::optional<std::uint32_t> ceiling;
    if (!deployment_minimum.empty()) {
        static const std::regex version(R"(([1-9][0-9]?)\.([0-9]{1,2})(\.([0-9]{1,2}))?)");
        std::smatch parts;
        if (!std::regex_match(deployment_minimum, parts, version))
            fail("Expected an explicit MAJOR.MINOR[.PATCH] Apple deployment target.");
        ceiling = (std::stoul(parts[1].str()) << 16) | (std::stoul(parts[2].str()) << 8) |
                  (parts[4].matched ? std::stoul(parts[4].str()) : 0u);
    }
    return ceiling;
}
} // namespace

AppleBinaryPlatform detect_thin_apple_archive_platform(const fs::path &archive) {
    switch (archive_platform(archive)) {
    case 1: return AppleBinaryPlatform::macos;
    case 2: return AppleBinaryPlatform::ios_device;
    case 7: return AppleBinaryPlatform::ios_simulator;
    }
    fail("Unsupported Mach-O platform.");
}

void verify_thin_apple_archive(const fs::path &archive, AppleBinaryPlatform platform,
                               const std::string &deployment_minimum) {
    const auto id = platform == AppleBinaryPlatform::macos ? 1u :
                    platform == AppleBinaryPlatform::ios_device ? 2u : 7u;
    const auto ceiling = apple_deployment_ceiling(deployment_minimum);
    (void)archive_platform(archive, id, ceiling);
}

static void verify_thin_framework_binary(const fs::path &binary, unsigned desired,
                                        const std::string &deployment_minimum,
                                        const std::string &expected_id,
                                        const std::string &destination) {
    if (!binary.is_absolute() || !fs::is_regular_file(binary) || binary != fs::weakly_canonical(binary))
        fail("Expected a canonical dynamic framework executable.");
    const auto size = fs::file_size(binary);
    if (size > static_cast<Offset>(std::numeric_limits<std::streamoff>::max()) || size < 32)
        fail("Invalid dynamic framework binary size.");
    std::ifstream stream(binary, std::ios::binary);
    const auto read = [&](Offset offset, std::size_t length) {
        if (offset > size || length > size - offset)
            fail("Truncated dynamic framework Mach-O data.");
        std::string bytes(length, '\0');
        if (!stream.seekg(static_cast<std::streamoff>(offset)) ||
            (length && !stream.read(bytes.data(), static_cast<std::streamsize>(length))))
            fail("Cannot read dynamic framework Mach-O data.");
        return bytes;
    };
    const auto header = read(0, 32);
    if (field32(header, 0) != 0xfeedfacf || field32(header, 12) != 6 ||
        field32(header, 4) != 0x0100000c || (field32(header, 8) & 0x00ffffff) != 0)
        fail("Expected a thin standard arm64 Mach-O dynamic library.");
    const auto maximum = apple_deployment_ceiling(deployment_minimum);
    if (!maximum) fail("Dynamic frameworks require an explicit deployment target.");
    const Offset end = field32(header, 20);
    const auto count = field32(header, 16);
    if (end > size - 32 || count > end / 8)
        fail("Invalid dynamic framework load command table.");
    Offset cursor = 0;
    bool saw_id = false, saw_build = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (end - cursor < 8) fail("Truncated dynamic framework load command.");
        const auto cmd = read(32 + cursor, 8);
        const auto kind = field32(cmd, 0);
        const Offset bytes = field32(cmd, 4);
        if (bytes < 8 || bytes % 8 || bytes > end - cursor)
            fail("Invalid dynamic framework load command size.");
        if (kind == 0x32) { // LC_BUILD_VERSION
            if (saw_build || bytes < 24) fail("Ambiguous dynamic framework build version.");
            saw_build = true;
            const auto version = read(32 + cursor, 24);
            if (24 + 8 * Offset(field32(version, 20)) != bytes ||
                field32(version, 8) != desired || field32(version, 12) == 0 ||
                field32(version, 12) > *maximum)
                fail("Dynamic framework platform or deployment target does not match the selected " + destination + ".");
        } else if (kind == 0x0d || kind == 0x0c) { // LC_ID_DYLIB / LC_LOAD_DYLIB
            if (bytes < 25 || bytes > 4096) fail("Invalid dynamic framework library name command.");
            const auto record = read(32 + cursor, static_cast<std::size_t>(bytes));
            const auto offset = field32(record, 8);
            const auto nul = record.find('\0', offset);
            if (offset < 24 || nul == std::string::npos || nul == offset)
                fail("Invalid dynamic framework library name.");
            const auto name = record.substr(offset, nul - offset);
            if (kind == 0x0d) {
                if (saw_id || name != expected_id) fail("Unexpected dynamic framework install name.");
                saw_id = true;
            } else if (name != "/usr/lib/libSystem.B.dylib") {
                fail("Unsupported additional dynamic framework dependency: " + name);
            }
        } else if (kind == 0x24 || kind == 0x25 || kind == 0x2f || kind == 0x30 ||
                   kind == 0x80000018u || kind == 0x8000001fu || kind == 0x20u ||
                   kind == 0x80000023u || kind == 0x8000001cu || kind == 0x27u ||
                   kind == 0x06u || kind == 0x07u || kind == 0x10u) {
            fail("Unsupported legacy deployment or dynamic loader command in dynamic framework.");
        }
        cursor += bytes;
    }
    if (cursor != end || !saw_id || !saw_build)
        fail("Dynamic framework is missing its install name or build version.");
}

void verify_thin_ios_framework_binary(const fs::path &binary, AppleBinaryPlatform platform,
                                      const std::string &deployment_minimum,
                                      const std::string &framework_name) {
    if (platform != AppleBinaryPlatform::ios_device && platform != AppleBinaryPlatform::ios_simulator)
        fail("Expected an iOS destination for a dynamic framework.");
    static const std::regex name_pattern("[A-Za-z_][A-Za-z0-9_]*");
    if (!std::regex_match(framework_name, name_pattern) || binary.filename() != framework_name ||
        binary.parent_path().filename() != framework_name + ".framework" ||
        !binary.is_absolute() || !fs::is_regular_file(binary) || binary != fs::weakly_canonical(binary))
        fail("Expected the canonical executable in a flat iOS framework.");
    const auto desired = platform == AppleBinaryPlatform::ios_device ? 2u : 7u;
    verify_thin_framework_binary(binary, desired, deployment_minimum,
                                 "@rpath/" + framework_name + ".framework/" + framework_name, "iOS SDK");
}

std::string macos_binary_architecture(const fs::path &build, VerifiedMacosToolchain *toolchain,
                                     bool require_verified_toolchain) {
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
        !values["CMAKE_C_COMPILER_TARGET"].empty() || !values["CMAKE_CXX_COMPILER_TARGET"].empty())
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
    // Ordinary native Apple Silicon configurations may also request an
    // explicit deployment target without a toolchain file. Use the same
    // SDK, compiler and evaluated-system proof before translating that
    // setting into Package.swift. Keep Linux archive validation unchanged.
    bool native_macos_deployment = false;
#if defined(__APPLE__)
    native_macos_deployment = architecture == "arm64" &&
                              !values["CMAKE_OSX_DEPLOYMENT_TARGET"].empty();
#endif
    if (require_verified_toolchain || !values["CMAKE_TOOLCHAIN_FILE"].empty() || native_macos_deployment) {
        if (!toolchain || architecture != "arm64")
            fail("XCFramework toolchain files require a verified arm64 macOS destination.");
        for (const auto *key : {"CMAKE_SYSROOT", "CMAKE_SYSROOT_COMPILE", "CMAKE_SYSROOT_LINK"})
            if (!values[key].empty()) fail("XCFramework toolchain files cannot override " + std::string(key) + ".");
#if defined(__APPLE__)
        toolchain->sdk_root = verify_native_macos_toolchain(build, architecture, values["CMAKE_OSX_SYSROOT"]);
        toolchain->minimum = normalize_macos_deployment_target(values["CMAKE_OSX_DEPLOYMENT_TARGET"]);
#else
        fail("XCFramework toolchain files require a macOS host.");
#endif
    }
    return architecture;
}

BinarySlice read_macos_binary_slice(const fs::path &bundle, const std::string &architecture) {
    return read_apple_binary_slice(bundle, AppleBinaryPlatform::macos, architecture);
}

static BinarySlice select_apple_binary_slice(const fs::path &bundle, AppleBinaryPlatform platform,
                                    const std::string &architecture) {
    const bool ios = platform != AppleBinaryPlatform::macos;
    const bool simulator = platform == AppleBinaryPlatform::ios_simulator;
    const auto platform_name = ios ? "ios" : "macos";
    const std::string destination = simulator ? "iOS Simulator" : ios ? "iOS" : "macOS";
    if (ios && architecture != "arm64")
        fail("iOS XCFramework mappings require a single arm64 architecture.");
    const auto plist = read_plist_json(bundle / "Info.plist");
    const auto &libraries = plist.at("AvailableLibraries");
    if (!libraries.is_array()) fail("Invalid XCFramework AvailableLibraries.");
    BinarySlice selected;
    const auto is_basename = [](const std::string &name) {
        return !name.empty() && name != "." && name != ".." && fs::path(name).filename() == name;
    };
    for (const auto &slice : libraries) {
        if (slice.at("SupportedPlatform") != platform_name) continue;
        if (simulator ? slice.value("SupportedPlatformVariant", "") != "simulator"
                      : slice.contains("SupportedPlatformVariant"))
            continue;
        const auto &architectures = slice.at("SupportedArchitectures");
        if (!architectures.is_array()) fail("Invalid XCFramework SupportedArchitectures.");
        if (std::find(architectures.begin(), architectures.end(), architecture) == architectures.end()) continue;
        if (!selected.archive.empty()) fail("Ambiguous " + destination + " XCFramework slice for " + architecture);
        if (ios && architectures.size() != 1)
            fail("iOS XCFramework mappings require a thin arm64 slice.");
        const auto id = slice.at("LibraryIdentifier").get<std::string>();
        const auto library = slice.at("LibraryPath").get<std::string>();
        const auto headers = slice.value("HeadersPath", "");
        if (!is_basename(id) || !is_basename(library) || (!headers.empty() && !is_basename(headers)))
            fail("XCFramework slice paths must be basenames.");
        selected.archive = bundle / id / library;
        if (!headers.empty()) selected.headers = bundle / id / headers;
    }
    if (selected.archive.empty()) fail("Missing " + destination + " XCFramework slice for " + architecture);
    return selected;
}

BinarySlice read_apple_binary_slice(const fs::path &bundle, AppleBinaryPlatform platform,
                                    const std::string &architecture) {
    const auto selected = select_apple_binary_slice(bundle, platform, architecture);
    if (platform != AppleBinaryPlatform::macos) {
        if (selected.archive.extension() != ".a" || !fs::is_regular_file(selected.archive) ||
            selected.archive != fs::weakly_canonical(selected.archive))
            fail("Expected a canonical static archive in the selected iOS XCFramework slice.");
        (void)archive_platform(selected.archive, platform == AppleBinaryPlatform::ios_simulator ? 7 : 2);
    }
    return selected;
}

fs::path verify_ios_dynamic_bundle(const fs::path &bundle, AppleBinaryPlatform destination,
                                  const std::string &deployment_minimum, const std::string &name) {
    if (destination == AppleBinaryPlatform::macos || bundle.extension() != ".xcframework" ||
        bundle.filename() != name + ".xcframework" || !bundle.is_absolute() ||
        bundle != fs::weakly_canonical(bundle) || !fs::is_directory(bundle))
        fail("Expected a canonical iOS XCFramework for the dynamic framework.");
    const auto regular = [](const fs::path &path) {
        return fs::is_regular_file(path) && path == fs::weakly_canonical(path);
    };
    if (!regular(bundle / "Info.plist")) fail("Missing regular XCFramework Info.plist.");
    const auto plist = read_plist_json(bundle / "Info.plist");
    if (!plist.at("AvailableLibraries").is_array() || plist.at("AvailableLibraries").size() != 2)
        fail("Expected exactly one device and one Simulator slice for a dynamic iOS XCFramework.");
    fs::path selected;
    for (const auto platform : {AppleBinaryPlatform::ios_device, AppleBinaryPlatform::ios_simulator}) {
        const auto slice = select_apple_binary_slice(bundle, platform, "arm64");
        const auto &framework = slice.archive;
        if (!slice.headers.empty() || framework.filename() != name + ".framework" ||
            !within(bundle, framework) || framework == bundle || !fs::is_directory(framework) ||
            framework != fs::weakly_canonical(framework) || !regular(framework / "Info.plist") ||
            !regular(framework / "Headers" / (name + ".h")) ||
            !regular(framework / "Modules/module.modulemap"))
            fail("Expected a flat iOS framework with regular metadata, umbrella header and module map.");
        const auto info = read_plist_json(framework / "Info.plist");
        if (info.value("CFBundleExecutable", "") != name || info.value("CFBundlePackageType", "") != "FMWK")
            fail("Unexpected executable metadata in a dynamic iOS framework.");
        verify_thin_ios_framework_binary(framework / name, platform, deployment_minimum, name);
        if (destination == platform) selected = framework;
    }
    return selected;
}

fs::path verify_macos_dynamic_bundle(const fs::path &bundle, const std::string &deployment_minimum,
                                    const std::string &name) {
    static const std::regex name_pattern("[A-Za-z_][A-Za-z0-9_]*");
    if (!std::regex_match(name, name_pattern) || bundle.filename() != name + ".xcframework" ||
        !bundle.is_absolute() || !fs::is_directory(bundle) || bundle != fs::weakly_canonical(bundle))
        fail("Expected a canonical macOS XCFramework for the dynamic framework.");
    const auto info_path = bundle / "Info.plist";
    if (!fs::is_regular_file(info_path) || info_path != fs::weakly_canonical(info_path))
        fail("Missing regular macOS XCFramework Info.plist.");
    const auto plist = read_plist_json(info_path);
    const auto &libraries = plist.at("AvailableLibraries");
    if (!libraries.is_array() || libraries.size() != 1 ||
        libraries.front().at("SupportedArchitectures") != Json::array({"arm64"}))
        fail("Expected one thin arm64 macOS dynamic XCFramework slice.");
    const auto slice = select_apple_binary_slice(bundle, AppleBinaryPlatform::macos, "arm64");
    const auto &framework = slice.archive;
    if (!slice.headers.empty() || framework.filename() != name + ".framework" || !within(bundle, framework))
        fail("Expected a versioned framework in the macOS XCFramework slice.");
    const auto aliases = checked_macos_framework_aliases(framework);
    const auto version = aliases.at("Versions/Current");
    const auto physical = framework / "Versions" / version;
    const auto info = read_plist_json(physical / "Resources/Info.plist");
    if (info.value("CFBundleExecutable", "") != name || info.value("CFBundlePackageType", "") != "FMWK")
        fail("Unexpected executable metadata in a dynamic macOS framework.");
    verify_thin_framework_binary(physical / name, 1u, deployment_minimum,
                                 "@rpath/" + name + ".framework/Versions/" + version.string() + "/" + name,
                                 "macOS SDK");
    return framework;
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
            BinaryMapping mapping{module, bundle, {}, {}, {}, {}};
            if (binary.contains("archiveHeaders")) {
                if (!raw_archive || fs::path(name.substr(5)).is_absolute() || binary.size() != 2 ||
                    !binary.at("archiveHeaders").is_string())
                    fail("archiveHeaders requires a project-relative file: archive and a local binaryTarget path.");
                mapping.archive_headers = binary.at("archiveHeaders").get<std::string>();
                if (mapping.archive_headers.empty() || mapping.archive_headers.is_absolute())
                    fail("archiveHeaders must name a project-relative public header directory.");
                for (const auto &part : mapping.archive_headers)
                    if (part == "." || part == ".." || part.empty() ||
                        !std::regex_match(part.string(), std::regex("[A-Za-z0-9_. -]+")))
                        fail("archiveHeaders must name a canonical directory inside the project.");
            } else if (binary.size() != 1) {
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
