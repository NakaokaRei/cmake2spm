#include "xcframework.hpp"
#include "xcframework_discovery.hpp"
#include "package_map.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#ifdef __APPLE__
#include <stdio.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

using namespace cmake2spm;

namespace {
struct Slice { AppleBinaryPlatform platform; fs::path archive, headers; };

AppleBinaryPlatform parse_destination(const std::string &name) {
    if (name == "macos") return AppleBinaryPlatform::macos;
    if (name == "ios") return AppleBinaryPlatform::ios_device;
    if (name == "ios-simulator") return AppleBinaryPlatform::ios_simulator;
    fail("Expected auto, macos, ios, or ios-simulator.");
}

fs::path canonical_input(const fs::path &path) {
    const auto full = fs::absolute(path);
    fs::path checked;
    for (const auto &component : full) {
        if (component == ".") continue;
        if (component == "..") fail("Parent traversal is not accepted in XCFramework paths.");
        checked /= component;
        if (fs::is_symlink(fs::symlink_status(checked)))
            fail("XCFramework paths must not traverse symlinks: " + path.string());
    }
    return fs::canonical(checked);
}

std::set<fs::path> header_files(const fs::path &headers) {
    if (!fs::is_directory(headers)) fail("Expected a directory of public headers.");
    std::set<fs::path> files;
    for (const auto &entry : fs::recursive_directory_iterator(headers)) {
        const auto type = entry.symlink_status().type();
        if (type == fs::file_type::directory) continue;
        if (type != fs::file_type::regular) fail("Header trees must not contain symlinks or special files.");
        const auto rel = entry.path().lexically_relative(headers);
        if (!header_extension(rel) && rel != "module.modulemap")
            fail("Unexpected non-header input: " + rel.string());
        files.insert(rel);
    }
    if (!files.count("module.modulemap") || files.size() < 2)
        fail("Expected public headers and a root module.modulemap.");
    return files;
}

#ifdef __APPLE__
struct SiblingStage {
    fs::path path;
    explicit SiblingStage(const fs::path &parent) {
        auto name = (parent / ".cmake2spm-xcframework.XXXXXX").string();
        if (!mkdtemp(name.data())) os_error("create XCFramework scratch directory");
        path = name;
    }
    ~SiblingStage() { std::error_code ignored; fs::remove_all(path, ignored); }
};

void run_xcodebuild(Strings args) {
    std::vector<char *> argv;
    for (auto &arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid = 0;
    // Manifest previews reserve stdout for Package.swift.
    posix_spawn_file_actions_t actions;
    const int setup = posix_spawn_file_actions_init(&actions);
    if (setup) fail("Cannot initialize xcodebuild output redirection: " + std::to_string(setup));
    const int redirect = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
    const int result = redirect == 0
        ? posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ)
        : redirect;
    posix_spawn_file_actions_destroy(&actions);
    if (result) fail("Cannot start xcodebuild: " + std::to_string(result));
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) os_error("wait for xcodebuild");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status)) fail("xcodebuild -create-xcframework failed.");
}
#endif
void pack_slices(const fs::path &requested, std::vector<Slice> slices) {
#ifndef __APPLE__
    fail("XCFramework creation requires macOS with Xcode.");
#else
    const SiblingStage stage(requested.parent_path());
    const auto output = stage.path / requested.filename();
    Strings args{"/usr/bin/xcodebuild", "-create-xcframework"};
    for (std::size_t i = 0; i < slices.size(); ++i) {
        auto &slice = slices[i];
        const auto slot = stage.path / std::to_string(i);
        const auto headers = slot / "Headers";
        fs::create_directories(headers);
        const auto archive = slot / slice.archive.filename();
        fs::copy_file(slice.archive, archive);
        for (const auto &rel : header_files(slice.headers)) {
            fs::create_directories((headers / rel).parent_path());
            fs::copy_file(slice.headers / rel, headers / rel);
        }
        verify_thin_apple_archive(archive, slice.platform);
        slice.archive = archive;
        slice.headers = headers;
        args.insert(args.end(), {"-library", archive.string(), "-headers", headers.string()});
    }
    args.insert(args.end(), {"-output", output.string()});
    run_xcodebuild(std::move(args));
    const auto plist = read_plist_json(output / "Info.plist");
    if (!plist.at("AvailableLibraries").is_array() || plist.at("AvailableLibraries").size() != slices.size())
        fail("Unexpected number of XCFramework slices.");
    for (const auto &slice : slices) {
        const auto actual = read_apple_binary_slice(output, slice.platform, "arm64");
        verify_thin_apple_archive(actual.archive, slice.platform);
        if (!archives_match(actual.archive, slice.archive) || actual.headers.empty() ||
            header_files(actual.headers) != header_files(slice.headers))
            fail("Packaged slice did not preserve its inputs.");
        for (const auto &rel : header_files(slice.headers))
            if (!archives_match(actual.headers / rel, slice.headers / rel))
                fail("Packaged header bytes changed.");
    }
    if (renamex_np(output.c_str(), requested.c_str(), RENAME_EXCL))
        os_error("publish XCFramework without replacing an existing destination");
#endif
}

}

int cmake2spm::run_xcframework_command(int argc, char **argv) {
    const std::string usage = "Usage: cmake2spm xcframework --check|--create OUTPUT.xcframework "
                              "SDK ARCHIVE.a HEADERS [SDK ARCHIVE.a HEADERS ...]";
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << usage << '\n';
        return 0;
    }
    if (argc < 6 || (argc - 3) % 3) fail(usage);
    const std::string mode = argv[1];
    if (mode != "--check" && mode != "--create") fail("Expected --check or --create.");
    const fs::path named = fs::absolute(argv[2]);
    const auto requested = canonical_input(named.parent_path()) / named.filename();
    if (requested.extension() != ".xcframework" || !fs::is_directory(requested.parent_path()))
        fail("Expected a new .xcframework path in an existing canonical directory.");
    if (exists_any(requested)) fail("Will not overwrite an existing output.");
    std::vector<Slice> slices;
    std::set<AppleBinaryPlatform> platforms;
    for (int i = 3; i < argc; i += 3) {
        const auto archive = canonical_input(argv[i+1]);
        const bool detect = std::string_view(argv[i]) == "auto";
        Slice row{detect ? detect_thin_apple_archive_platform(archive) : parse_destination(argv[i]),
                  archive, canonical_input(argv[i+2])};
        if (!platforms.insert(row.platform).second) fail("Duplicate platform slice.");
        if (!detect) verify_thin_apple_archive(row.archive, row.platform);
        header_files(row.headers);
        if (requested.parent_path() == row.headers || within(row.headers, requested.parent_path()))
            fail("Output must not be inside an input header directory.");
        if (!slices.empty() && row.archive.filename() != slices.front().archive.filename())
            fail("All archives must use the same library filename.");
        slices.push_back(row);
    }
    if (mode == "--check") {
        std::cout << "Validated " << slices.size() << " input slices\n";
        return 0;
    }
    pack_slices(requested, std::move(slices));
    std::cout << requested.string() << '\n';
    return 0;
}

void cmake2spm::pack_static_xcframework(const fs::path &output, const fs::path &archive,
                                        const fs::path &headers, AppleBinaryPlatform platform) {
    const auto requested = canonical_input(output.parent_path()) / output.filename();
    if (requested.extension() != ".xcframework" || !fs::is_directory(requested.parent_path()) ||
        exists_any(requested))
        fail("Expected a new .xcframework path in an existing canonical directory.");
    Slice slice{platform, canonical_input(archive), canonical_input(headers)};
    verify_thin_apple_archive(slice.archive, slice.platform);
    header_files(slice.headers);
    if (within(slice.headers, requested.parent_path()))
        fail("Output must not be inside an input header directory.");
    pack_slices(requested, {std::move(slice)});
}

void cmake2spm::combine_single_slice_ios_xcframeworks(const fs::path &output, const fs::path &device,
                                                     const fs::path &simulator) {
    const auto requested = canonical_input(output.parent_path()) / output.filename();
    const auto device_input = canonical_input(device), simulator_input = canonical_input(simulator);
    if (requested.extension() != ".xcframework" || !fs::is_directory(requested.parent_path()) ||
        exists_any(requested) || within(device_input, requested) || within(simulator_input, requested) ||
        device_input == simulator_input || device_input.filename() != simulator_input.filename() ||
        requested.filename() != device_input.filename())
        fail("Expected matching iOS XCFramework names and a separate, new output path.");
    const auto read_slice = [&](const fs::path &input, AppleBinaryPlatform platform) {
        const auto plist = read_plist_json(input / "Info.plist");
        const auto &libraries = plist.at("AvailableLibraries");
        if (!libraries.is_array() || libraries.size() != 1)
            fail("Each input XCFramework must contain exactly one iOS slice.");
        const auto slice = read_apple_binary_slice(input, platform, "arm64");
        return Slice{platform, canonical_input(slice.archive), canonical_input(slice.headers)};
    };
    const auto device_slice = read_slice(device_input, AppleBinaryPlatform::ios_device);
    const auto simulator_slice = read_slice(simulator_input, AppleBinaryPlatform::ios_simulator);
    if (device_slice.archive.filename() != simulator_slice.archive.filename())
        fail("The device and Simulator archive filenames differ.");
    const auto public_headers = header_files(device_slice.headers);
    if (public_headers != header_files(simulator_slice.headers))
        fail("The device and Simulator XCFramework header sets differ.");
    for (const auto &path : public_headers)
        if (!archives_match(device_slice.headers / path, simulator_slice.headers / path))
            fail("The device and Simulator XCFramework headers differ: " + path.generic_string());
    pack_slices(requested, {device_slice, simulator_slice});
}

namespace cmake2spm {
// A File API archive inside an XCFramework is stronger evidence than a name
// search: validate each precise folder and slice before named mapping.
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_apple_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, bool forward_private_interfaces, bool allow_dynamic,
    const std::string &macos_minimum, bool allow_proven_raw_archives) {
    std::vector<std::pair<std::string, BinaryMapping>> result;
    std::set<std::string> observed_imports;
    std::size_t imports = 0;
    for (const auto &edge : owner.value("linkLibraries", Json::array())) {
        // Discovery does not claim inherited edges; the ordinary graph checks
        // still have to validate any propagated link or include metadata.
        if (edge.contains("fromDependency")) continue;
        const auto found = abstract_entries.find(edge.value("id", ""));
        if (found == abstract_entries.end()) continue;
        auto imported = read_reply(reply_file(reply, found->second));
        if (forward_private_interfaces && !imported.value("imported", false) &&
            imported.value("type", "") == "INTERFACE_LIBRARY") {
            // Discover a candidate only. The PRIVATE INTERFACE analysis below
            // still proves scope, ownership, and all usage requirements.
            const auto links = imported.value("interfaceLinkLibraries", Json::array());
            if (links.size() != 1 || !is_direct_link(imported, links.front())) continue;
            const auto leaf = abstract_entries.find(links.front().value("id", ""));
            if (leaf == abstract_entries.end()) continue;
            imported = read_reply(reply_file(reply, leaf->second));
        }
        const auto type = imported.value("type", "");
        const bool dynamic = macos_minimum.empty() && allow_dynamic && !forward_private_interfaces && type == "SHARED_LIBRARY";
        if (!imported.value("imported", false) || (type != "STATIC_LIBRARY" && !dynamic)) continue;
        ++imports;
        const auto artifacts = imported.value("artifacts", Json::array());
        if (artifacts.size() != 1) continue;
        const fs::path archive = artifacts.front().at("path").get<std::string>();
        if (!archive.is_absolute() || archive.extension() != (dynamic ? ".framework" : ".a")) continue;
        fs::path bundle;
        for (auto dir = archive.parent_path(); !dir.empty() && dir != dir.root_path();
             dir = dir.parent_path()) {
            if (dir.extension() != ".xcframework") continue;
            if (!bundle.empty()) fail("An imported archive has multiple XCFramework parent directories.");
            bundle = dir;
        }
        if (bundle.empty()) continue;
        const auto name = imported.at("name").get<std::string>();
        if (edge.contains("fragment") || !is_direct_link(owner, edge) ||
            !within(root, bundle) || !within(bundle, archive) ||
            archive != fs::weakly_canonical(archive) ||
            (dynamic ? !fs::is_directory(archive) : !fs::is_regular_file(archive)))
            fail(std::string(dynamic ? "An existing XCFramework requires a direct named import and a canonical local framework: "
                                     : "An existing XCFramework requires a direct named import and a canonical local archive: ") + name);
        const auto relative = bundle.lexically_relative(root);
        const auto module = bundle.stem().string();
        if (!std::regex_match(module, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
            !std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+(::[A-Za-z0-9_.+-]+)*")))
            fail("An existing XCFramework requires a valid module and CMake target name.");
        for (const auto &part : relative)
            if (part == "." || part == ".." || !std::regex_match(part.string(), std::regex("[A-Za-z0-9_. -]+")))
                fail("An existing XCFramework requires a canonical package-relative path.");
        if (!observed_imports.insert(name).second)
            fail("An existing XCFramework has a repeated direct CMake link: " + name);
        if (!macos_minimum.empty()) {
            const auto selected = read_macos_binary_slice(bundle, "arm64");
            const auto module_map = selected.headers / "module.modulemap";
            if (selected.archive != archive || selected.headers.empty() ||
                selected.headers != fs::weakly_canonical(selected.headers) ||
                !fs::is_regular_file(module_map) || module_map != fs::weakly_canonical(module_map))
                fail("Automatic macOS XCFramework reuse requires the selected archive and a regular module map: " + name);
            verify_thin_apple_archive(archive, AppleBinaryPlatform::macos, macos_minimum);
        }
        BinaryMapping mapping{module, relative, {}, {}, {}, {}};
        mapping.ios_dynamic_framework = dynamic;
        result.emplace_back(name, std::move(mapping));
    }
    if (!allow_proven_raw_archives && !result.empty() && imports != result.size())
        fail(std::string("--auto-xcframework cannot mix existing ") + (macos_minimum.empty() ? "iOS" : "macOS") +
             " XCFrameworks with unresolved imported static libraries.");
    return result;
}

namespace {
std::vector<std::pair<std::string, BinaryMapping>> infer_existing_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, const std::string &minimum,
    AppleBinaryPlatform platform, bool skip_simple_wrapper) {
    std::vector<std::pair<std::string, BinaryMapping>> result;
    std::set<std::string> observed, visited_wrappers;
    const std::string platform_name = platform == AppleBinaryPlatform::macos ? "macOS" : "iOS";
    // Only discover candidates. The ordinary target graph proves ownership,
    // PRIVATE scope, compile edges, usage requirements and the flattened tree.
    std::function<void(const std::string &, const Json &)> visit_wrapper =
        [&](const std::string &id, const Json &wrapper) {
        if (!visited_wrappers.insert(id).second)
            fail("Repeated or cyclic " + platform_name + " INTERFACE forwarding wrapper: " + id);
        for (const auto &link : wrapper.value("interfaceLinkLibraries", Json::array())) {
            const auto child = link.value("id", "");
            const auto found = abstract_entries.find(child);
            if (found == abstract_entries.end()) continue; // ordinary source leaf
            const auto imported = read_reply(reply_file(reply, found->second));
            if (!imported.value("imported", false)) {
                if (imported.value("type", "") != "INTERFACE_LIBRARY") continue;
                if (link.contains("fragment") || !is_direct_link(wrapper, link))
                    fail("Automatic " + platform_name + " INTERFACE forwarding requires a direct named wrapper link: " + child);
                visit_wrapper(child, imported);
                continue;
            }
            const auto name = imported.at("name").get<std::string>();
            const auto reject = [&] {
                fail("Automatic " + platform_name + " INTERFACE forwarding requires a local named static XCFramework import: " + name);
            };
            const auto artifacts = imported.value("artifacts", Json::array());
            if (imported.value("type", "") != "STATIC_LIBRARY" || artifacts.size() != 1 ||
                link.contains("fragment") || !is_direct_link(wrapper, link) ||
                !std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+(::[A-Za-z0-9_.+-]+)*"))) reject();
            const fs::path archive = artifacts.front().at("path").get<std::string>();
            if (!archive.is_absolute() || archive.extension() != ".a" || !within(root, archive) ||
                archive != fs::weakly_canonical(archive) || !fs::is_regular_file(archive)) reject();
            fs::path bundle;
            for (auto dir = archive.parent_path(); dir != root && within(root, dir); dir = dir.parent_path()) {
                if (dir.extension() != ".xcframework") continue;
                if (!bundle.empty()) reject();
                bundle = dir;
            }
            if (bundle.empty()) reject();
            const auto module = bundle.stem().string();
            const auto relative = bundle.lexically_relative(root);
            if (!std::regex_match(module, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
                !observed.insert(name).second) reject();
            for (const auto &part : relative)
                if (part == "." || part == ".." || !std::regex_match(part.string(), std::regex("[A-Za-z0-9_. -]+")))
                    reject();
            const auto selected = read_apple_binary_slice(bundle, platform, "arm64");
            if (selected.archive != archive || selected.headers.empty() ||
                selected.headers != fs::weakly_canonical(selected.headers) ||
                !fs::is_directory(selected.headers) ||
                !fs::is_regular_file(selected.headers / "module.modulemap") ||
                selected.headers / "module.modulemap" != fs::weakly_canonical(selected.headers / "module.modulemap"))
                reject();
            verify_thin_apple_archive(archive, platform, minimum);
            BinaryMapping mapping{module, relative, {}, {}, {}, {}};
            result.emplace_back(name, std::move(mapping));
        }
    };
    for (const auto &edge : owner.value("linkLibraries", Json::array())) {
        const auto id = edge.value("id", "");
        const auto wrapper_entry = abstract_entries.find(id);
        if (wrapper_entry == abstract_entries.end() || edge.contains("fragment") ||
            !is_direct_link(owner, edge)) continue;
        const auto wrapper = read_reply(reply_file(reply, wrapper_entry->second));
        if (wrapper.value("type", "") != "INTERFACE_LIBRARY" || wrapper.value("imported", false)) continue;
        const auto links = wrapper.value("interfaceLinkLibraries", Json::array());
        // Keep a simple single imported leaf on its established iOS discovery
        // route. A singleton child wrapper still needs recursive discovery.
        if (skip_simple_wrapper && links.size() == 1) {
            const auto child = abstract_entries.find(links.front().value("id", ""));
            if (child == abstract_entries.end()) continue;
            const auto node = read_reply(reply_file(reply, child->second));
            if (node.value("type", "") != "INTERFACE_LIBRARY" || node.value("imported", false)) continue;
        }
        visit_wrapper(id, wrapper);
    }
    return result;
}

} // namespace

std::vector<std::pair<std::string, BinaryMapping>> infer_existing_macos_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, const std::string &minimum) {
    return infer_existing_forwarded_bundles(root, owner, reply, abstract_entries, minimum,
                                            AppleBinaryPlatform::macos, false);
}

std::vector<std::pair<std::string, BinaryMapping>> infer_existing_ios_forwarded_bundles(
    const fs::path &root, const Json &owner, const fs::path &reply,
    const std::map<std::string, Json> &abstract_entries, AppleBinaryPlatform platform,
    const std::string &minimum) {
    if (platform == AppleBinaryPlatform::macos) fail("Expected an iOS forwarding destination.");
    return infer_existing_forwarded_bundles(root, owner, reply, abstract_entries, minimum, platform, true);
}

} // namespace cmake2spm
