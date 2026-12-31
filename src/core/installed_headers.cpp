#include "installed_headers.hpp"
#include "native_zlib.hpp"
#include "installed_header_layout.hpp"
#include "installed_directory_layout.hpp"
#include "installed_trace_layout.hpp"
#include "installed_split_layout.hpp"
#include "installed_namespaced_layout.hpp"
#include "installed_threads_probe.hpp"
#include "files.hpp"

#include <algorithm>

namespace cmake2spm {
namespace {

bool direct_install(const Json &directory, const Json &installer) {
    const auto &trace = directory.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(installer.at("backtrace").get<std::size_t>());
    return node.contains("command") &&
        trace.at("commands").at(node.at("command").get<std::size_t>()) == "install";
}

// Recognize only a prefix-relative install include destination; no installed
// files are read and no host installation paths enter the generated package.
std::optional<fs::path> install_destination(const Json &target, const fs::path &raw) {
    if (raw.empty() || raw != raw.lexically_normal()) return {};
    if (std::find(raw.begin(), raw.end(), "..") != raw.end()) return {};
    if (!raw.is_absolute()) return raw;
    const fs::path prefix(target.at("install").at("prefix").at("path").get<std::string>());
    if (!prefix.is_absolute() || prefix != prefix.lexically_normal() ||
        std::find(prefix.begin(), prefix.end(), "..") != prefix.end() || !within(prefix, raw) || raw == prefix)
        return {};
    return raw.lexically_relative(prefix);
}

} // namespace

std::optional<InstalledHeaderPlan> infer_installed_source_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const fs::path &reply, const fs::path &root, const fs::path &cmake_root,
    const fs::path &build_root, bool native_zlib_probe) {
    try {
        if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false) ||
            target.at("id") != entry.at("id")) return {};
        for (const auto *key : {"link", "archive", "dependencies", "orderDependencies",
                               "fileDependencies", "objectDependencies"})
            if (populated(target, key)) return {};
        bool native_threads = false;
        if (cmake_root == root) {
            const auto abstract = configuration.value("abstractTargets", Json::array());
            if (abstract.size() == 1 && abstract.at(0).value("name", "") == "Threads::Threads") {
                const auto &dependency = abstract.at(0);
                const auto imported = read_reply(reply_file(reply, dependency));
                for (const auto &edge : target.value("linkLibraries", Json::array()))
                    if (edge.value("id","") == dependency.at("id") &&
                        verify_native_libc_threads_link(configuration, target, dependency, imported,
                                                        edge, root, build_root))
                        native_threads = true;
            }
        }
        if (!native_threads && (populated(target, "compileDependencies") ||
                                populated(target, "interfaceCompileDependencies"))) return {};
        const auto native_math_only = [&](const char *key) {
            const auto items = target.value(key, Json::array());
            return items.empty() || (items.size() == 1 && items.at(0).value("fragment", "") == "m" &&
                !items.at(0).contains("id") && !items.at(0).contains("targetId") &&
                items.at(0).contains("backtrace"));
        };
        const bool has_link = populated(target, "linkLibraries") || populated(target, "interfaceLinkLibraries");
        if (has_link && !native_threads) {
            if (!native_math_only("linkLibraries") || !native_math_only("interfaceLinkLibraries") ||
                !populated(target, "linkLibraries") || !populated(target, "interfaceLinkLibraries") ||
                target.at("linkLibraries") != target.at("interfaceLinkLibraries")) return {};
            const auto &trace = target.at("backtraceGraph");
            const auto &site = trace.at("nodes").at(target.at("linkLibraries").at(0).at("backtrace").get<std::size_t>());
            if (!site.contains("command") || trace.at("commands").at(site.at("command").get<std::size_t>()) != "target_link_libraries")
                return {};
        }
        if (!has_link && cmake_root == root)
            if (const auto split = infer_split_installed_headers(configuration, entry, target, reply, root, build_root, native_zlib_probe))
                return split;
        if (!has_link && cmake_root == root)
            if (const auto directory = infer_installed_directory_layout(configuration, entry, target, reply, root, build_root))
                return directory;
        const auto &groups = target.at("compileGroups");
        if (groups.size() != 1 || (groups.at(0).value("language", "") != "C" &&
                                   groups.at(0).value("language", "") != "CXX")) return {};
        const auto &target_paths = target.at("paths");
        const auto &directory_entry = configuration.at("directories").at(entry.at("directoryIndex").get<std::size_t>());
        if (directory_entry.at("source") != target_paths.at("source") ||
            directory_entry.at("build") != target_paths.at("build") ||
            !directory_entry.value("hasInstallRule", false)) return {};
        const auto source_dir = fs::weakly_canonical(cmake_root / target_paths.at("source").get<std::string>());
        const auto build_dir = fs::weakly_canonical(build_root / target_paths.at("build").get<std::string>());
        if (!within(root, source_dir) || !within(build_root, build_dir) ||
            within(build_root / "_deps", build_dir) || !fs::is_directory(source_dir) || !fs::is_directory(build_dir))
            return {};
        // A directory-wide file installer has no targetId. Attribute it only
        // when the selected static library is the unique library in that
        // CMake directory. Ordinary executables/utilities do not claim it.
        const auto &targets = configuration.at("targets");
        std::size_t owner_index = 0, count = 0;
        for (const auto &index : directory_entry.at("targetIndexes")) {
            const auto i = index.get<std::size_t>();
            const auto &candidate = targets.at(i);
            const auto info = read_reply(reply_file(reply, candidate));
            const auto type = info.value("type", "");
            if (candidate.at("id") == entry.at("id")) {
                ++count; owner_index = i;
            } else if (type != "EXECUTABLE" && type != "UTILITY") return {};
        }
        if (count != 1) return {};
        const auto directory = read_reply(reply_file(reply, directory_entry));
        if (directory.at("paths") != target_paths) return {};
        const auto artifacts = target.at("artifacts");
        const auto destinations = target.at("install").at("destinations");
        if (artifacts.size() != 1 || destinations.size() != 1) return {};
        const auto artifact = artifacts.at(0).at("path").get<std::string>();
        if (fs::path(artifact).extension() != ".a") return {};
        std::optional<Json> headers;
        fs::path header_destination;
        bool installed_target = false;
        std::set<fs::path> install_metadata, exported_metadata_names, document_candidates;
        if (native_zlib_probe)
            if (const auto metadata = inert_native_zlib_probe_metadata(build_root))
                install_metadata.insert(*metadata);
        const auto &installers = directory.at("installers");
        for (const auto &installer : installers) {
            const fs::path raw_destination(installer.value("destination", ""));
            const auto destination = install_destination(target, raw_destination);
            const auto type = installer.value("type", "");
            if (type == "target" && installer.contains("targetId") && installer.at("targetId") == entry.at("id")) {
                if (installed_target || !direct_install(directory, installer) || !installer.contains("targetIndex") ||
                    installer.at("targetIndex") != owner_index || installer.at("paths") != Json::array({artifact}) ||
                    installer.at("destination") != destinations.at(0).at("path")) return {};
                installed_target = true;
            }
            if (destination && !destination->empty() && *destination->begin() == "include") {
                if (type != "file" || !direct_install(directory, installer) ||
                    installer.contains("rename") ||
                    installer.value("isOptional", false) || installer.value("isExcludeFromAll", false))
                    return {};
                const auto &paths = installer.at("paths");
                if (!paths.is_array() || paths.empty()) return {};
                if (!headers) {
                    headers = paths;
                    header_destination = *destination;
                } else {
                    if (header_destination != *destination) return {};
                    for (const auto &path : paths) {
                        if (std::find(headers->begin(), headers->end(), path) != headers->end()) return {};
                        headers->push_back(path);
                    }
                }
            } else if (type == "file" && direct_install(directory, installer)) {
                // A project may configure package metadata in the same binary
                // directory. Only recognize evaluated installed .cmake/.pc
                // outputs, not arbitrary files with those extensions.
                for (const auto &path : installer.at("paths")) {
                    const auto file = cmake_root / path.get<std::string>();
                    if (within(build_dir, file) && file == fs::weakly_canonical(file) && fs::is_regular_file(file)) {
                        if (file.extension() == ".cmake" || file.extension() == ".pc")
                            install_metadata.insert(file);
                        else if (destination && within(fs::path("share/doc"), *destination) &&
                                 file.parent_path() == build_root && !installer.contains("rename") &&
                                 !installer.value("isOptional", false) && !installer.value("isExcludeFromAll", false) &&
                                 (file.extension() == "" || file.extension() == ".txt" || file.extension() == ".md"))
                            document_candidates.insert(file);
                    }
                }
            } else if (type == "export" && direct_install(directory, installer)) {
                const auto owners = installer.value("exportTargets", Json::array());
                if (std::any_of(owners.begin(), owners.end(), [&](const Json &owner) { return owner.at("id") == entry.at("id"); }))
                    for (const auto &path : installer.at("paths")) {
                        const auto filename = fs::path(path.get<std::string>()).filename();
                        if (filename.extension() == ".cmake") exported_metadata_names.insert(filename);
                    }
            }
        }
        if (!headers || headers->empty() || !installed_target) return {};
        if (cmake_root != root) {
            if (has_link || groups.at(0).value("language", "") != "C" ||
                header_destination != "include" || source_dir != cmake_root) return {};
            return infer_nested_source_install_headers(target, *headers, groups.at(0).at("includes"),
                                                      root, cmake_root, build_root);
        }
        const bool cxx = groups.at(0).value("language", "") == "CXX";
        if (cxx && has_link) return {};
        // A native Threads link is admitted only for the namespaced
        // configure-generated header proof below, not the other layouts.
        if (!native_threads) {
            const auto source_only = infer_source_only_install_headers(target, *headers,
                groups.at(0), root, source_dir, build_root, header_destination);
            if (source_only) return source_only;
        }
        if (cxx) return {};
        if (source_dir == root && build_dir == build_root)
            if (const auto namespaced = infer_namespaced_installed_headers(configuration, entry, target, directory, *headers,
                    header_destination, root, build_root, native_zlib_probe, native_threads))
                return namespaced;
        if (native_threads) return {};
        // Projects may additionally export a build-tree copy beside their
        // evaluated installed package configuration. Allow only the exact
        // export filename proven by CMake's installer for this library.
        const auto config_metadata = install_metadata;
        for (const auto &config : config_metadata) {
            if (config.extension() != ".cmake") continue;
            for (const auto &name : exported_metadata_names) {
                const auto file = config.parent_path() / name;
                if (fs::is_regular_file(file) && file == fs::weakly_canonical(file))
                    install_metadata.insert(file);
            }
        }
        if (!has_link && !populated(target, "interfaceIncludes") && header_destination == "include") {
            if (const auto mirrored = infer_mirrored_install_headers(target, *headers, groups.at(0).at("includes"),
                                                             root, source_dir, build_root, build_dir))
                return mirrored;
            if (source_dir == root && build_dir == build_root)
                return infer_private_root_install_headers(configuration, entry, target, *headers,
                                                         root, build_root, install_metadata, reply);
            return {};
        }
        if (!has_link)
            if (const auto configured = infer_direct_configured_install_headers(target, *headers, groups.at(0).at("includes"),
                                                                                     root, source_dir, build_root, build_dir, install_metadata))
                return configured;
        if (source_dir == root && build_dir == build_root && header_destination == "include") {
            // Only the narrowed subdirectory layout uses this extra metadata
            // proof. The existing root and mirrored layouts remain unchanged.
            auto metadata = install_metadata;
            const auto auxiliary = infer_installed_auxiliary_metadata(root, build_root,
                target.at("name").get<std::string>(), document_candidates, install_metadata);
            metadata.insert(auxiliary.begin(), auxiliary.end());
            if (const auto subdirectory = infer_subdirectory_configured_install_headers(target, *headers,
                    groups.at(0).at("includes"), root, build_root, metadata))
                return subdirectory;
        }
        if (source_dir == root && build_dir == build_root)
            return infer_traced_root_install_headers(configuration, entry, target, *headers, reply, root, build_root, install_metadata);
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
