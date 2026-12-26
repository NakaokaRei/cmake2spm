#include "conversion.hpp"
#include "artifactbundle.hpp"
#include "cmake.hpp"
#include "compile_settings.hpp"
#include "fetchcontent.hpp"
#include "files.hpp"
#include "public_headers.hpp"
#include "inferred_archive.hpp"
#include "manifest.hpp"
#include "resources.hpp"
#include "target_path.hpp"
#include "xcframework.hpp"
#include "xcframework_discovery.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#if defined(__APPLE__)
#include <stdio.h>
#endif

namespace cmake2spm {

namespace {
void require_native_linux_destination(const fs::path &build, const std::string &triple) {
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

std::set<fs::path> validate_public_interface_exports(const std::vector<Json> &nodes,
                                       const fs::path &root, const fs::path &build_root,
                                       const std::map<fs::path, fs::path> &exports, bool cxx) {
    const auto include_root = [&](const Json &node) {
        const auto includes = node.value("interfaceIncludes", Json::array());
        if (includes.size() != 1)
            fail("Public header-only interfaces require one public include root per target.");
        const auto &include = includes.front();
        const fs::path path = include.at("path").get<std::string>();
        if (!path.is_absolute() || path != fs::weakly_canonical(path) || path == root ||
            !within(root, path) || within(build_root, path) || !fs::is_directory(path) ||
            include.value("isSystem", false) || include.contains("languages"))
            fail("Public interface headers must come from ordinary include roots inside the staged project.");
        return path;
    };
    std::set<fs::path> roots;
    for (const auto &node : nodes) {
        const auto include = include_root(node);
        for (const auto &seen : roots)
            if (within(seen, include) || within(include, seen))
                fail("Public interface include roots must not overlap.");
        roots.insert(include);
    }
    const std::regex portable_path("[A-Za-z0-9_./+-]+");
    std::map<fs::path, fs::path> expected;
    std::map<std::string, fs::path> portable_names;
    for (const auto &include : roots) {
        bool saw_header = false;
        for (const auto &entry : fs::recursive_directory_iterator(include)) {
            const auto path = entry.path();
            const auto relative = path.lexically_relative(include);
            if (!std::regex_match(relative.generic_string(), portable_path) ||
                path != fs::weakly_canonical(path) || entry.is_symlink())
                fail("Unsupported path in public interface headers: " + relative.generic_string());
            auto folded = relative.generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto [prior, inserted] = portable_names.emplace(folded, relative);
            if (!inserted && prior->second != relative)
                fail("Case-insensitive public interface header collision: " + relative.generic_string());
            if (entry.is_directory()) continue;
            if (!entry.is_regular_file() || (path.extension() != ".h" && (!cxx || path.extension() != ".hpp")) ||
                !expected.emplace(relative, path).second)
                fail("Unsupported or conflicting public interface header: " + relative.generic_string());
            saw_header = true;
        }
        if (!saw_header) fail("Expected at least one supported header in each public include root.");
    }
    if (expected != exports)
        fail("--public-interface-headers requires every header in the public include roots to be explicitly exported at its original relative path.");
    return roots;
}

void convert(const Options &o, bool allow_existing_ios_bundle = true,
             const fs::path &staged_macos_bundle = {}) {
    const auto root = fs::weakly_canonical(o.project);
    Strings target_excludes;
    std::vector<fs::path> folded_target_excludes;
    std::set<fs::path> exclusion_protected_paths;
    const bool staged_output = !o.print_manifest && !o.stage_dir.empty();
    const auto portable_key = [](const fs::path &path) {
        auto key = path.lexically_normal().generic_string();
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return fs::path(key);
    };
    const auto reject_exclusion = [&](const fs::path &path, const char *kind) {
        if ((!staged_output && folded_target_excludes.empty()) || path.empty() || !within(root, path)) return;
        const auto relative = portable_key(path.lexically_relative(root));
        if (staged_output && std::string_view(kind) != "target exclusion")
            exclusion_protected_paths.insert(relative);
        for (std::size_t i = 0; i < folded_target_excludes.size(); ++i) {
            const auto &excluded = folded_target_excludes[i];
            if (within(excluded, relative) || (std::string_view(kind) != "compiled source" && within(relative, excluded)))
                fail("--target-exclude overlaps a " + std::string(kind) + ": " + target_excludes[i]);
        }
    };
    for (const auto &entry : o.target_excludes) {
        const fs::path path(entry);
        const auto full = root / path;
        if (path.empty() || path.is_absolute() || path.has_root_path() || path != path.lexically_normal() ||
            path == "." || path.filename().empty() || !within(root, full) ||
            full != fs::weakly_canonical(full) || !fs::is_directory(full))
            fail("--target-exclude requires an existing project-relative directory: " + entry);
        (void)swift(path.generic_string());
        reject_exclusion(full, "target exclusion");
        target_excludes.push_back(path.generic_string());
        folded_target_excludes.push_back(portable_key(path));
    }
    std::optional<ResourcePlan> resource_plan;
    if (!o.resources.empty() || !o.configured_resources.empty())
        resource_plan.emplace(root, o.resources, o.resource_extensions);
    const auto manifest = root / "Package.swift";
    if (!o.print_manifest && exists_any(manifest))
        fail("Package.swift already exists; refusing to overwrite it.");
    const auto cmake_root = fs::weakly_canonical(root / o.cmake_source);
    if (!within(root, cmake_root) || !fs::is_regular_file(cmake_root / "CMakeLists.txt"))
        fail("Expected CMakeLists.txt inside the package root.");
    const bool generate_module = !o.header.empty();
    const bool export_headers = !o.exported_headers.empty();
    const auto auxiliary = root / "SwiftPMHeaders";
    const auto header_root = fs::weakly_canonical(export_headers ? auxiliary / o.module_name
                                      : generate_module ? auxiliary : root / o.headers);
    if (!o.executable && !o.auto_headers && (header_root == root || !within(root, header_root)))
        fail("Public headers must be in a subdirectory.");
    std::string modulemap;
    if (!o.print_manifest && (export_headers || generate_module) && exists_any(auxiliary))
        fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    if (!o.executable && !o.auto_headers && !generate_module && !export_headers && !fs::is_directory(header_root))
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

    std::map<std::string, std::set<fs::path>> supplied_headers;
    std::set<std::string> used_header_utilities;
    for (const auto &entry : o.prebuilt_headers) {
        const auto equals = entry.find('=');
        const auto utility = entry.substr(0, equals);
        if (equals == std::string::npos ||
            !std::regex_match(utility, std::regex("[A-Za-z0-9_.+-]+")))
            fail("Expected --prebuilt-header UTILITY=HEADER.");
        const fs::path relative = entry.substr(equals + 1);
        const auto file = root / relative;
        if (relative.is_absolute() || file != fs::weakly_canonical(file) || !within(root, file) ||
            !header_extension(file) || !fs::is_regular_file(file))
            fail("Prebuilt header must already exist as a regular file in the staged source tree.");
        if (!supplied_headers[utility].insert(file).second)
            fail("Duplicate prebuilt header for " + utility);
    }
    auto mappings = read_package_map(o.package_map);
    const auto &package_map = mappings.package;
    auto &binaries = mappings.binaries;
    for (const auto &[key, binary] : binaries) {
        reject_exclusion(root / binary.path, "mapped XCFramework");
        if (binary.archive_headers.empty()) continue;
        if (o.stage_dir.empty() || o.forward_private_interfaces || o.export_dependency_headers ||
            o.auto_fetchcontent || !o.fetchcontent_sources.empty())
            fail("archiveHeaders requires a staged local library with a direct archive link.");
        reject_exclusion(root / binary.archive_headers, "static archive header directory");
        const auto output_key = portable_key(binary.path);
        if (std::count_if(binaries.begin(), binaries.end(), [&portable_key, &output_key](const auto &entry) {
                return portable_key(entry.second.path) == output_key;
            }) != 1)
            fail("archiveHeaders requires a unique XCFramework output.");
    }
    for (const auto &file : o.resources) reject_exclusion(root / fs::path(file), "runtime resource");
    const auto resource_path_key = [](const fs::path &path) {
        auto name = path.lexically_normal().generic_string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    };
    std::set<std::string> local_resource_paths;
    const auto reject_resource_bundle = [&](const fs::path &bundle) {
        const auto prefix = resource_path_key(bundle) + "/";
        const auto entry = local_resource_paths.lower_bound(prefix);
        if (entry != local_resource_paths.end() && entry->rfind(prefix, 0) == 0)
            fail("Runtime resource overlaps an XCFramework mapping: " + *entry);
    };
    if (resource_plan) {
        if (package_map)
            fail("Resources with --package-map require binaryTarget mappings, not Swift package products.");
        for (const auto &requested : o.resources)
            local_resource_paths.insert(resource_path_key(requested));
        for (const auto &[key, binary] : binaries) {
            if (!binary.url.empty())
                fail("Resources require a local XCFramework binaryTarget mapping.");
            reject_resource_bundle(binary.path);
        }
    }
    const auto reject_resource_archive = [&](const fs::path &archive) {
        if (resource_plan && within(root, archive) &&
            local_resource_paths.count(resource_path_key(archive.lexically_relative(root))))
            fail("Runtime resource overlaps a linked binary archive: " + archive.lexically_relative(root).generic_string());
    };
    if ((o.forward_private_interfaces || o.export_dependency_headers) && package_map)
        fail("Header export and INTERFACE forwarding support binaryTarget mappings, not Swift package products.");
    if (o.private_interfaces && package_map)
        fail("--private-interfaces supports binaryTarget mappings, not mappings to Swift packages.");
    if ((!o.fetchcontent_sources.empty() || o.auto_fetchcontent) && package_map)
        fail("FetchContent staging only supports binaryTarget package mappings.");
    const TempDirectory build;
    const auto build_root = fs::canonical(build.path);
    auto defines = o.defines;
    std::vector<fs::path> explicit_archives;
    for (const auto &[key, mapping] : binaries)
        if (key.rfind("file:", 0) == 0)
            explicit_archives.push_back(root / fs::path(key.substr(5)));
    const auto fetch_specs = o.auto_fetchcontent ? acquire_fetchcontent(root, cmake_root, defines, explicit_archives)
        : o.fetchcontent_sources;
    const auto fetched = prepare_fetchcontent(fetch_specs, root, build_root, defines, explicit_archives);
    std::set<fs::path> used_payloads;
    for (const auto &snapshot : fetched) {
        reject_exclusion(snapshot.source, "FetchContent source tree");
        const auto prefix = resource_path_key(snapshot.source.lexically_relative(root)) + "/";
        const auto item = local_resource_paths.lower_bound(prefix);
        if (item != local_resource_paths.end() && item->rfind(prefix, 0) == 0)
            fail("Runtime resource overlaps a FetchContent source tree: " + *item);
    }
    const bool has_fetch = !fetched.empty();
    const bool fetch_header_executable = has_fetch && o.executable;
    if (fetch_header_executable && (fetched.size() != 1 || fetched.front().binary_only))
        fail("An executable requires one fetched header-only source dependency.");
    fs::path executable_header_root;
    std::string executable_header_owner;
    std::optional<std::size_t> executable_header_link_site;
    bool executable_header_used = false;
    if (!o.fetch_generated_headers.empty() && (fetched.size() != 1 || fetched.front().binary_only))
        fail("--fetch-generated-header requires exactly one FetchContent source.");
    fs::path fetch_generated_include;
    bool fetch_generated_used_by_owner = false;
    if (o.private_interfaces || o.public_interface_headers || o.forward_private_interfaces)
        add_interface_probe(build_root, defines, o.public_interface_headers || o.forward_private_interfaces);
    if (o.system_sqlite3) add_sqlite_probe(build_root, defines);
    configure(cmake_root, build.path, defines, o.print_manifest);
    if (resource_plan) resource_plan->add_configured(build_root, o.configured_resources);
    std::map<fs::path, std::string> raw_binary_paths;
    for (const auto &[key, mapping] : binaries) {
        if (key.rfind("file:", 0) != 0) continue;
        const fs::path archive = root / fs::path(key.substr(5));
        if (archive != fs::weakly_canonical(archive) || !fs::is_regular_file(archive) ||
            !raw_binary_paths.emplace(archive, key).second)
            fail("A file: mapping must name one existing canonical archive.");
    }
    const bool auto_artifact = !o.artifact_triple.empty();
    const auto ios = (o.auto_xcframework || !binaries.empty())
        ? read_inferred_ios_destination(build_root) : std::nullopt;
    VerifiedMacosToolchain toolchain;
    const auto binary_arch = ios ? std::string("arm64") :
        (binaries.empty() && !o.auto_xcframework ? std::string{} : macos_binary_architecture(build_root, &toolchain, !staged_macos_bundle.empty()));
    const auto apple_platform = !ios ? AppleBinaryPlatform::macos :
        ios->simulator ? AppleBinaryPlatform::ios_simulator : AppleBinaryPlatform::ios_device;
    if (ios && !o.macos_minimum.empty())
        fail("An iOS-only XCFramework cannot be combined with --macos-minimum.");
    if (!toolchain.minimum.empty() && !o.macos_minimum.empty() &&
        normalize_macos_deployment_target(o.macos_minimum) != toolchain.minimum)
        fail("--macos-minimum conflicts with CMAKE_OSX_DEPLOYMENT_TARGET.");
    const auto &macos_minimum = toolchain.minimum.empty() ? o.macos_minimum : toolchain.minimum;
    std::map<fs::path, BinarySlice> binary_slices;
    struct ArchivePackInput { fs::path archive, headers; };
    std::map<fs::path, ArchivePackInput> archives_to_pack;
    const auto approved_headers = stage_generated_headers(root, build_root, o.generated_headers);
    const auto staged_sources = stage_generated_sources(root, build_root, o.generated_sources);
    std::set<fs::path> used_generated_sources;
    const auto exports = select_exports(root, o.exported_headers);
    const auto reply = build.path / ".cmake/api/v1/reply";
    std::string generator;
    const auto configuration = read_configuration(reply, o.configuration, (o.executable || o.multiple_products) ? &generator : nullptr,
                                                  auto_artifact ? "--auto-artifactbundle" : o.auto_xcframework ? "--auto-xcframework" : (package_map || !binaries.empty()) ? "--package-map" : o.auto_headers ? "--auto-headers" :
                                                  o.public_interface_headers ? "--public-interface-headers" :
                                                  o.export_dependency_headers ? "--export-dependency-headers" :
                                                  o.forward_private_interfaces ? "--forward-private-interfaces" : nullptr);
    std::map<std::string, Json> entries;
    std::string selected_id;
    std::map<std::string, std::string> available_products;
    std::set<std::string> selected_products;
    std::string package_name = o.module_name;
    for (const auto &entry : configuration.at("targets")) {
        const auto id = entry.at("id").get<std::string>();
        if (!entries.emplace(id, entry).second) fail("Duplicate CMake target ID: " + id);
        if (o.multiple_products) {
            const auto target = read_reply(reply_file(reply, entry));
            const auto &type = target.at("type");
            if (type != "STATIC_LIBRARY" && type != "SHARED_LIBRARY" && type != "EXECUTABLE") continue;
            const auto &paths = target.at("paths");
            const auto source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
            const auto binary = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
            if (!within(cmake_root, source) || !within(build_root, binary) || within(build_root / "_deps", binary))
                continue;
            const auto name = entry.at("name").get<std::string>();
            if (!available_products.emplace(name, id).second) fail("Ambiguous CMake target: " + name);
            continue;
        }
        if (entry.at("name") != o.target) continue;
        if (!selected_id.empty()) fail("Ambiguous CMake target: " + o.target);
        selected_id = id;
    }
    if (o.multiple_products) {
        for (const auto &name : o.product_targets) {
            const auto found = available_products.find(name);
            if (found == available_products.end())
                fail("Not a project-owned CMake library or executable: " + name);
            if (!selected_products.insert(found->second).second) fail("Duplicate CMake target selection: " + name);
        }
        if (o.product_targets.empty())
            for (const auto &[name, id] : available_products) {
                if (o.export_dependency_headers &&
                    read_reply(reply_file(reply, entries.at(id))).at("type") != "STATIC_LIBRARY")
                    fail("Automatic PUBLIC header export requires only local static library products. Select target names explicitly or disable this CMake target: " + name);
                selected_products.insert(id);
            }
        if (selected_products.empty()) fail("No project-owned CMake libraries or executables found.");
        for (const auto &project : configuration.at("projects"))
            if (!project.contains("parentIndex")) {
                if (!package_name.empty()) fail("Expected a single top-level CMake project.");
                package_name = project.at("name").get<std::string>();
            }
        if (package_name.empty()) fail("Expected a named top-level CMake project.");
        selected_id = *selected_products.begin();
    } else if (selected_id.empty()) fail("CMake target not found: " + o.target);
    std::map<std::string, Json> abstract_entries;
    for (const auto &entry : configuration.value("abstractTargets", Json::array())) {
        const auto id = entry.at("id").get<std::string>();
        if (entries.count(id) || !abstract_entries.emplace(id, entry).second)
            fail("Duplicate CMake target ID: " + id);
    }
    const bool uses_dynamic_macos_bundle = !staged_macos_bundle.empty();
    if (uses_dynamic_macos_bundle) {
        if (!o.auto_xcframework || !staged_output || ios || !allow_existing_ios_bundle ||
            binary_arch != "arm64" || toolchain.sdk_root.empty() || toolchain.minimum.empty() ||
            o.multiple_products || o.executable || package_map || !binaries.empty() || has_fetch ||
            o.private_interfaces || o.public_interface_headers || o.forward_private_interfaces ||
            o.export_dependency_headers || resource_plan || !o.prebuilt_headers.empty() ||
            !o.generated_headers.empty() || !o.generated_sources.empty() || cmake_root != root)
            fail("Versioned macOS XCFramework reuse requires one explicitly selected local static library "
                 "and a verified native arm64 macOS deployment target.");
        const auto owner = read_reply(reply_file(reply, entries.at(selected_id)));
        if (owner.value("type", "") != "STATIC_LIBRARY")
            fail("Versioned macOS XCFramework reuse requires a static source library.");
        const auto module = staged_macos_bundle.stem().string();
        const auto expected = verify_macos_dynamic_bundle(root / staged_macos_bundle, toolchain.minimum, module);
        const auto links = owner.value("linkLibraries", Json::array());
        for (const auto &edge : links) {
            if (edge.contains("fragment") || !is_direct_link(owner, edge)) continue;
            const auto found = abstract_entries.find(edge.value("id", ""));
            if (found == abstract_entries.end()) continue;
            const auto imported = read_reply(reply_file(reply, found->second));
            const auto artifacts = imported.value("artifacts", Json::array());
            if (!imported.value("imported", false) || imported.value("type", "") != "SHARED_LIBRARY" ||
                !plain_imported_library(imported) || artifacts.size() != 1 ||
                artifacts.front().value("path", "") != expected.string())
                continue;
            if (!binaries.empty()) fail("Multiple direct imports refer to the same dynamic macOS framework.");
            BinaryMapping mapping;
            mapping.name = module;
            mapping.path = staged_macos_bundle;
            mapping.macos_dynamic_framework = true;
            binaries.emplace(imported.at("name").get<std::string>(), std::move(mapping));
        }
        if (binaries.empty())
            fail("The staged versioned macOS framework must be used by a directly linked imported SHARED target.");
        reject_exclusion(root / staged_macos_bundle, "inferred dynamic macOS XCFramework");
    }
    bool reused_ios_bundle = false;
    if (allow_existing_ios_bundle && ios && o.auto_xcframework) {
        std::map<fs::path, std::string> import_by_bundle, import_by_module;
        Strings owners{selected_id};
        if (o.multiple_products) owners.assign(selected_products.begin(), selected_products.end());
        auto bind_import = [&](auto &identities, const fs::path &key, const std::string &name) {
            const auto [found, inserted] = identities.emplace(portable_key(key), name);
            if (!inserted && found->second != name)
                fail("Conflicting automatic iOS XCFramework imports for " + key.generic_string());
        };
        std::set<std::string> visited;
        while (!owners.empty()) {
            const auto id = std::move(owners.back());
            owners.pop_back();
            if (!visited.insert(id).second) continue;
            const auto owner = read_reply(reply_file(reply, entries.at(id)));
            if (owner.value("type", "") == "STATIC_LIBRARY") {
                for (const auto &edge : owner.value("linkLibraries", Json::array())) {
                    const auto child = entries.find(edge.value("id", ""));
                    if (child == entries.end() || edge.contains("fragment") || !is_direct_link(owner, edge))
                        continue;
                    const auto node = read_reply(reply_file(reply, child->second));
                    if (node.value("type", "") != "STATIC_LIBRARY" || node.value("imported", false) ||
                        populated(node, "objectDependencies") || populated(node, "archive"))
                        continue;
                    const auto &paths = node.at("paths");
                    const auto source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                    const auto binary = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                    if (within(cmake_root, source) && within(build_root, binary) && !within(build_root / "_deps", binary))
                        owners.push_back(child->first);
                }
            }
            for (const auto &[name, binary] : infer_existing_ios_bundles(root, owner, reply, abstract_entries,
                                                                          o.forward_private_interfaces,
                                                                          id == selected_id && !o.multiple_products &&
                                                                          !o.export_dependency_headers && !resource_plan &&
                                                                          o.prebuilt_headers.empty())) {
                reject_exclusion(root / binary.path, "inferred existing XCFramework");
                reject_resource_bundle(binary.path);
                bind_import(import_by_bundle, binary.path, name);
                bind_import(import_by_module, fs::path(binary.name), name);
                // The named mapping checks each selected archive, module map and include path.
                const auto [found, inserted] = binaries.emplace(name, binary);
                if (!inserted && found->second.path != binary.path)
                    fail("CMake import refers to more than one iOS XCFramework: " + name);
                reused_ios_bundle = true;
            }
        }
    }
    if (o.multiple_products && o.auto_xcframework && !reused_ios_bundle)
        fail("--auto-xcframework with product selection or discovery requires an existing iOS XCFramework directly linked by a selected source target or its in-tree static dependency.");
    if (o.auto_xcframework && o.export_dependency_headers && !reused_ios_bundle)
        fail("--auto-xcframework with --export-dependency-headers requires an existing local iOS XCFramework.");
    if (o.auto_xcframework && o.forward_private_interfaces && !reused_ios_bundle)
        fail("--auto-xcframework with --forward-private-interfaces requires an existing local iOS XCFramework.");
    if (o.auto_xcframework && resource_plan && !reused_ios_bundle)
        fail("--auto-xcframework with runtime resources requires an existing local iOS XCFramework.");
    if (o.auto_xcframework && !o.prebuilt_headers.empty() && !reused_ios_bundle)
        fail("--auto-xcframework with --prebuilt-header requires an existing local iOS XCFramework.");
    const bool uses_dynamic_ios_bundle = std::any_of(binaries.begin(), binaries.end(),
        [](const auto &entry) { return entry.second.ios_dynamic_framework; });
    if (uses_dynamic_ios_bundle && binaries.size() != 1)
        fail("Automatic dynamic iOS XCFramework reuse requires exactly one private framework dependency.");
    const bool mapped_ios = ios.has_value() && !binaries.empty() && (!o.auto_xcframework || reused_ios_bundle);
    if (mapped_ios) {
        if ((!reused_ios_bundle && binaries.size() != 1) || package_map || has_fetch ||
            o.private_interfaces || o.public_interface_headers ||
            ((!o.prebuilt_headers.empty() || resource_plan) && !reused_ios_bundle) ||
            !o.generated_headers.empty() || !o.generated_sources.empty() || o.executable ||
            (o.multiple_products && !reused_ios_bundle))
            fail("iOS binaryTarget mappings require one direct local imported archive in an ordinary static source graph.");
        for (const auto &[key, binary] : binaries)
            if (key.rfind("file:", 0) == 0 || !binary.url.empty() || !binary.archive_headers.empty())
                fail("iOS binaryTarget mappings require a named CMake import and an existing local XCFramework.");
    }
    std::optional<InferredArchive> inferred_archive;
    std::string inferred_id, inferred_key;
    if ((o.auto_xcframework && !reused_ios_bundle && !uses_dynamic_macos_bundle) || auto_artifact) {
        const std::string opt = auto_artifact ? "--auto-artifactbundle" : "--auto-xcframework";
        if (cmake_root != root) fail(opt + " requires a top-level CMake project.");
        if (auto_artifact) require_native_linux_destination(build_root, o.artifact_triple);
        else if (binary_arch != "arm64") fail(opt + " requires a standard arm64 Apple destination.");
        const auto owner = read_reply(reply_file(reply, entries.at(selected_id)));
        const auto selected_links = owner.value("linkLibraries", Json::array());
        for (const auto &edge : selected_links) {
            const auto found = abstract_entries.find(edge.value("id", ""));
            if (found == abstract_entries.end()) continue;
            const auto candidate = read_reply(reply_file(reply, found->second));
            if (!candidate.value("imported", false) || candidate.value("type", "") != "STATIC_LIBRARY")
                continue;
            if (inferred_archive) fail(opt + " currently requires one directly linked imported static archive.");
            inferred_archive = infer_private_archive(root, owner, candidate);
            inferred_id = found->first;
        }
        if (!inferred_archive)
            fail(opt + " found no directly linked imported static archive with declared public headers.");
        reject_exclusion(inferred_archive->archive, "inferred static archive");
        reject_exclusion(inferred_archive->headers_root, "inferred archive header directory");
        if (exists_any(root / "SwiftPMBinaryArtifacts"))
            fail(opt + " will not overwrite SwiftPMBinaryArtifacts.");
        const auto destination = fs::path("SwiftPMBinaryArtifacts") /
            (inferred_archive->module + (auto_artifact ? ".artifactbundle" : ".xcframework"));
        inferred_key = "file:" + inferred_archive->archive.lexically_relative(root).generic_string();
        BinaryMapping binary;
        binary.name = inferred_archive->module;
        binary.path = destination;
        binary.linux_artifact = auto_artifact;
        binary.archive_headers = inferred_archive->headers_root.lexically_relative(root);
        binaries.emplace(inferred_key, std::move(binary));
    }
    const auto has_interface_proof = [&](const std::string &name) {
        const auto config = configuration.at("name").get<std::string>();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+")) ||
            (!config.empty() && !std::regex_match(config, std::regex("[A-Za-z0-9_.+-]+"))))
            return false;
        const auto proof = build_root / "cmake2spm-interface" / config / (name + ".txt");
        return within(build_root, proof) && proof == fs::weakly_canonical(proof) &&
               fs::is_regular_file(proof) && fs::file_size(proof) == 0;
    };
    std::set<std::string> interfaces_checked, interfaces_active;
    std::vector<Json> public_interface_nodes;
    const std::string interface_scope = o.public_interface_headers ? "public INTERFACE" : "private INTERFACE";
    std::function<void(const std::string &)> prove_header_only_interface;
    prove_header_only_interface = [&](const std::string &id) {
        if (interfaces_checked.count(id)) return;
        if (!interfaces_active.insert(id).second)
            fail("Cycle in " + interface_scope + " dependencies: " + id);
        const auto entry = abstract_entries.find(id);
        if (entry == abstract_entries.end())
            fail("A " + interface_scope + " dependency must not link a compiled target: " + id);
        const auto node = read_reply(reply_file(reply, entry->second));
        const auto name = node.at("name").get<std::string>();
        if (node.at("type") != "INTERFACE_LIBRARY" || node.value("imported", false) ||
            node.at("id") != id || !has_interface_proof(name))
            fail("Unsupported " + interface_scope + " dependency (not proven header-only): " + name);
        for (const auto *field : {"artifacts", "archive", "link", "dependencies", "orderDependencies",
                                  "fileDependencies", "objectDependencies", "sources", "interfaceSources",
                                  "interfaceSourceIndexes", "compileGroups", "linkLibraries", "compileDependencies"})
            if (populated(node, field))
                fail("Unsupported " + interface_scope + " metadata " + field + ": " + name);
        std::set<std::string> link_ids;
        for (const auto &edge : node.value("interfaceLinkLibraries", Json::array())) {
            if (!edge.contains("id") || edge.contains("fragment") || !is_direct_link(node, edge))
                fail("Unsupported " + interface_scope + " linker input: " + name);
            link_ids.insert(edge.at("id").get<std::string>());
        }
        std::set<std::string> compile_ids;
        for (const auto &edge : node.value("interfaceCompileDependencies", Json::array()))
            compile_ids.insert(edge.at("id").get<std::string>());
        if (link_ids != compile_ids)
            fail("A " + interface_scope + " dependency has unmatched compile and link requirements: " + name);
        for (const auto &child : link_ids) prove_header_only_interface(child);
        interfaces_active.erase(id);
        interfaces_checked.insert(id);
        if (o.public_interface_headers) public_interface_nodes.push_back(node);
    };
    bool processed_forwarder = false;
    std::string system_zlib_id, system_sqlite3_id, mapped_package_id;
    std::map<std::string, std::string> used_binaries;
    std::map<fs::path, std::string> fetched_ids;
    std::map<std::string, std::set<std::string>> fetch_link_graph;
    std::map<std::string, Target> converted;
    // Only headers already verified in a target's evaluated compile command
    // can be carried to its PUBLIC consumers.
    std::map<std::string, std::map<fs::path, bool>> public_binary_headers;
    std::map<std::string, std::set<fs::path>> public_implicit_xcframework_headers;
    std::map<std::string, std::set<fs::path>> verified_implicit_xcframework_headers;
    std::string cxx_standard;
    std::set<std::string> c_dialects;
    std::set<std::string> active, names, converted_sources;
    Strings active_path;
    std::map<std::string, std::set<std::string>> direct_dependencies, narrow_private_links;
    SourceHeaderLinkSites narrow_private_sites;
    std::set<fs::path> product_header_roots;
    std::set<std::string> edited_definitions;
    std::function<const Target &(const std::string &, bool)> analyze;
    analyze = [&](const std::string &id, bool object_edge) -> const Target & {
        if (const auto existing = converted.find(id); existing != converted.end()) {
            const bool converted_as_object = !existing->second.object_artifacts.empty();
            if (object_edge != converted_as_object)
                fail("Unexpected object library relationship: " + id);
            return existing->second;
        }
        if (!active.insert(id).second) {
            std::string cycle;
            for (auto member = std::find(active_path.begin(), active_path.end(), id);
                 member != active_path.end(); ++member) {
                if (!cycle.empty()) cycle += " -> ";
                cycle += entries.at(*member).at("name").get<std::string>();
            }
            cycle += " -> " + entries.at(id).at("name").get<std::string>();
            fail("Cycle in linked CMake targets: " + cycle);
        }
        active_path.push_back(id);
        if (o.executable && active.size() > 3)
            fail("An executable may link at most two in-tree static dependencies in a chain.");
        const auto entry = entries.find(id);
        if (entry == entries.end()) fail("A linked target is not an in-tree build target: " + id);
        const auto target = read_reply(reply_file(reply, entry->second));
        Target result;
        const bool published = o.multiple_products && selected_products.count(id);
        result.name = !o.multiple_products && id == selected_id ? o.module_name : target.at("name").get<std::string>();
        const auto type = target.at("type").get<std::string>();
        if (ios && ((!mapped_ios && id != selected_id) || type != "STATIC_LIBRARY" || object_edge ||
                    populated(target, "objectDependencies") || populated(target, "archive")))
            fail(mapped_ios ? "iOS XCFramework mappings require ordinary static CMake source targets."
                            : "iOS XCFramework conversion requires a single ordinary static CMake source target.");
        const FetchContentSource *origin = nullptr;
        if (has_fetch) {
            if (fetch_header_executable) {
                if (object_edge || populated(target, "objectDependencies") ||
                    (id == selected_id ? type != "EXECUTABLE" : type != "STATIC_LIBRARY"))
                    fail("FetchContent executable mode requires an executable and at most one local static library.");
                if (id != selected_id) {
                    for (const auto *key : {"dependencies", "orderDependencies", "interfaceCompileDependencies",
                                            "interfaceIncludes", "interfaceDefines", "interfaceCompileOptions"})
                        if (populated(target, key))
                            fail("A FetchContent executable's local static dependency may not link compiled libraries or export compile settings.");
                }
            }
            if ((!fetch_header_executable && type != "STATIC_LIBRARY") || object_edge || populated(target, "archive"))
                fail("FetchContent staging only supports ordinary static source libraries.");
            const auto &paths = target.at("paths");
            const auto target_source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
            const auto target_build = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
            for (const auto &snapshot : fetched) {
                if (!within(snapshot.source, target_source) && !within(snapshot.build, target_build)) continue;
                if (snapshot.binary_only || origin || target_source != snapshot.source ||
                    target_build != snapshot.build || id == selected_id)
                    fail("FetchContent target does not match the staged source and expected build directory.");
                const auto [entry, inserted] = fetched_ids.emplace(snapshot.source, id);
                if (!inserted && entry->second != id)
                    fail("FetchContent staging supports exactly one linked target per declared source.");
                origin = &snapshot;
                if (!o.fetch_generated_headers.empty())
                    fetch_generated_include = stage_fetch_generated_headers(snapshot.build, snapshot.source,
                                                                             o.fetch_generated_headers);
            }
            if (!origin && id != selected_id &&
                (!within(cmake_root, target_source) || !within(build_root, target_build) ||
                 within(build_root / "_deps", target_build)))
                fail("FetchContent staging could not identify this target as a project-owned source library.");
        }
        const bool is_fetched = origin != nullptr;
        if (fetch_header_executable && is_fetched)
            fail("FetchContent executable mode cannot link a compiled FetchContent target.");
        // Normalize internal target names; keep the public module name explicit.
        if (o.multiple_products || id != selected_id)
            std::replace(result.name.begin(), result.name.end(), '-', '_');
        auto comparable_name = result.name;
        if (o.multiple_products || reused_ios_bundle || uses_dynamic_macos_bundle)
            std::transform(comparable_name.begin(), comparable_name.end(), comparable_name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!std::regex_match(result.name, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
            !names.insert(comparable_name).second)
            fail("Invalid or duplicate SwiftPM target name: " + result.name);
        if (o.multiple_products) {
            if (type != "EXECUTABLE") {
                result.headers = published && populated(target, "interfaceIncludes")
                    ? read_public_include(target, root, build_root) : auxiliary / result.name;
                if (result.headers.parent_path() != auxiliary) {
                    for (const auto &other : product_header_roots)
                        if (within(result.headers, other) || within(other, result.headers))
                            fail("Overlapping public header directories in multiple-product conversion: " + result.name);
                    product_header_roots.insert(result.headers);
                }
            }
        } else {
            result.headers = id == selected_id
                ? (o.auto_headers ? read_public_include(target, root, build_root) : header_root)
                : auxiliary / result.name;
        }

        if (o.system_sqlite3 && (id != selected_id || type != "STATIC_LIBRARY"))
            fail("--system-sqlite3 requires a standalone static C library.");
        if (o.system_zlib && id == selected_id && type != "STATIC_LIBRARY")
            fail("--system-zlib requires a static library.");
        if ((package_map || !binaries.empty()) && type != "STATIC_LIBRARY")
            fail("--package-map requires a static library.");
        result.dynamic = type == "SHARED_LIBRARY";
        result.executable = type == "EXECUTABLE" && (published || (id == selected_id && o.executable));
        if (o.executable && id == selected_id && !result.executable)
            fail("--executable requires a CMake EXECUTABLE target.");
        if ((o.executable || result.executable) && (object_edge || populated(target, "objectDependencies")))
            fail("Object dependencies are not supported for executables.");
        if (o.executable && id != selected_id) {
            if (type != "STATIC_LIBRARY" || populated(target, "archive"))
                fail("Executable dependencies must be in-tree static libraries without custom archive options.");
            result.executable_archive_chain.push_back(read_static_archive(target, build_root));
        }
        if (result.executable && populated(target, "interfaceLinkLibraries"))
            fail("An executable may not declare interface link libraries.");
        if (object_edge) {
            if (type != "OBJECT_LIBRARY" || populated(target, "dependencies") ||
                populated(target, "objectDependencies") || populated(target, "linkLibraries") ||
                populated(target, "interfaceLinkLibraries"))
                fail("Expected a leaf OBJECT_LIBRARY for a declared object dependency: " + result.name);
            result.object_artifacts = read_object_artifacts(target, build_root);
        } else if (type != "STATIC_LIBRARY" && !result.dynamic && !result.executable) {
            fail("Only static and standalone shared libraries can be converted as products.");
        }
        if (result.dynamic) {
            if ((!published && id != selected_id) || populated(target, "dependencies") || !o.extra_libraries.empty() ||
                populated(target, "linkLibraries") || populated(target, "interfaceLinkLibraries") ||
                populated(target, "objectDependencies"))
                fail("Shared libraries must be the sole target with no explicit link dependencies.");
            validate_shared_link(target.at("link"));
        } else if (!result.executable && populated(target, "link")) {
            fail("Custom or object build inputs are not supported: " + result.name);
        }
        if (populated(target, "fileDependencies"))
            fail("Custom or object build inputs are not supported: " + result.name);
        auto &libraries = result.libraries;
        std::set<std::string> direct, object_ids;
        std::set<fs::path> pending_objects;
        const auto add_dependency = [&](const std::string &dependency_id, const Target &dependency) {
            if (o.multiple_products && (dependency.dynamic || dependency.executable))
                fail("A converted product cannot link another shared library or executable: " + dependency.name);
            if (!direct.insert(dependency_id).second) return;
            result.dependencies.push_back(swift(dependency.name));
            if (o.executable) {
                if (direct.size() != 1)
                    fail("Executable static dependencies must form one non-branching chain.");
                for (const auto &archive : dependency.executable_archive_chain) {
                    const auto &chain = result.executable_archive_chain;
                    if (std::find(chain.begin(), chain.end(), archive) != chain.end())
                        fail("Multiple executable dependencies claim the same archive.");
                    result.executable_archive_chain.push_back(archive);
                }
            }
            result.reachable.insert(dependency_id);
            result.reachable.insert(dependency.reachable.begin(), dependency.reachable.end());
        };
        for (const auto &edge : target.value("objectDependencies", Json::array())) {
            const auto dependency_id = edge.at("id").get<std::string>();
            if (!object_ids.insert(dependency_id).second)
                fail("Duplicate object dependency: " + dependency_id);
            const auto &dependency = analyze(dependency_id, true);
            add_dependency(dependency_id, dependency);
            for (const auto &path : dependency.object_artifacts)
                if (!pending_objects.insert(path).second)
                    fail("Multiple dependencies claim the same object artifact: " + path.string());
        }
        std::set<std::string> ignored_utilities;
        std::set<fs::path> required_prebuilt_headers;
        for (const auto &edge : target.value("orderDependencies", Json::array())) {
            const auto dependency = edge.at("id").get<std::string>();
            if (object_ids.count(dependency)) continue;
            if (!supplied_headers.empty() && edge.contains("backtrace")) {
                const auto utility_entry = entries.find(dependency);
                if (utility_entry != entries.end()) {
                    const auto &backtrace = target.at("backtraceGraph");
                    const auto &node = backtrace.at("nodes").at(edge.at("backtrace").get<std::size_t>());
                    const auto utility = read_reply(reply_file(reply, utility_entry->second));
                    const auto name = utility.at("name").get<std::string>();
                    const auto declared = supplied_headers.find(name);
                    if (declared != supplied_headers.end() && utility.at("type") == "UTILITY" &&
                        node.contains("command") &&
                        backtrace.at("commands").at(node.at("command").get<std::size_t>()) == "add_dependencies" &&
                        !populated(utility, "dependencies") && !populated(utility, "orderDependencies") &&
                        !populated(utility, "linkLibraries") && !populated(utility, "interfaceLinkLibraries") &&
                        !populated(utility, "compileGroups") && !populated(utility, "compileDependencies") &&
                        !populated(utility, "fileDependencies") && !populated(utility, "artifacts")) {
                        ignored_utilities.insert(dependency);
                        used_header_utilities.insert(name);
                        required_prebuilt_headers.insert(declared->second.begin(), declared->second.end());
                        continue;
                    }
                }
            }
            fail("Unsupported non-link build dependency: " + dependency);
        }
        std::set<fs::path> used_raw_links, raw_bundle_headers, required_archive_headers;
        std::map<fs::path, std::size_t> forwarded_raw_headers;
        std::set<fs::path> used_forwarded_raw_headers;
        const auto add_raw_binary_link = [&](const fs::path &archive, const std::string &key_name) {
            if (!used_raw_links.insert(archive).second)
                fail("A file: binary mapping requires a unique archive link.");
            reject_resource_archive(archive);
            const auto &binary = binaries.at(key_name);
            const auto bundle = root / binary.path;
            if (bundle != fs::weakly_canonical(bundle))
                fail("Expected a canonical file: mapping's XCFramework path.");
            const auto [used, inserted] = used_binaries.emplace(key_name, archive.string());
            if ((inserted && !names.insert(binary.name).second) ||
                (!inserted && used->second != archive.string()))
                fail("Ambiguous or duplicate binary module: " + binary.name);
            if (!binary.archive_headers.empty()) {
                if (type != "STATIC_LIBRARY" || object_edge || (!binary.linux_artifact && binary_arch != "arm64"))
                    fail("Generated binary artifacts require a supported static library.");
                const auto header_path = root / binary.archive_headers;
                if (!within(root, archive) || header_path != fs::weakly_canonical(header_path) ||
                    !fs::is_directory(header_path) || within(header_path, result.headers) ||
                    within(result.headers, header_path))
                    fail("archiveHeaders requires a distinct canonical project header directory.");
                const auto interfaces = target.value("interfaceIncludes", Json::array());
                for (const auto &include : interfaces) {
                    const auto path = fs::weakly_canonical(include.at("path").get<std::string>());
                    if (within(path, header_path) || within(header_path, path))
                        fail("archiveHeaders currently supports private CMake include directories only.");
                }
                if (!required_archive_headers.insert(header_path).second)
                    fail("archiveHeaders may not share a CMake include directory in one target.");
                if (const auto [pack, added] = archives_to_pack.emplace(bundle, ArchivePackInput{archive, header_path});
                    !added && (pack->second.archive != archive || pack->second.headers != header_path))
                    fail("Conflicting inputs for a generated XCFramework.");
                else if (added) {
                    if (exists_any(bundle)) fail("archiveHeaders will not overwrite an existing XCFramework.");
                    if (ios) verify_thin_apple_archive(archive, apple_platform, ios->minimum);
                    else if (!binary.linux_artifact && !toolchain.sdk_root.empty())
                        verify_thin_apple_archive(archive, apple_platform, macos_minimum);
                    else if (!binary.linux_artifact && detect_thin_apple_archive_platform(archive) != AppleBinaryPlatform::macos)
                        fail("Mach-O platform does not match the CMake macOS destination.");
                }
                result.dependencies.push_back(swift(binary.name));
                return header_path;
            }
            auto slice = binary_slices.find(bundle);
            if (!fs::is_directory(bundle))
                fail("Expected the file: mapping's XCFramework in the staged source tree.");
            if (slice == binary_slices.end())
                slice = binary_slices.emplace(bundle, read_macos_binary_slice(bundle, binary_arch)).first;
            if (slice->second.archive.extension() != ".a" || !archives_match(archive, slice->second.archive))
                fail("The raw archive differs from the selected XCFramework slice.");
            if (!toolchain.sdk_root.empty())
                verify_thin_apple_archive(archive, apple_platform, macos_minimum);
            if (inserted && !binary.url.empty())
                verify_binary_zip(binary.verification_zip, bundle, binary.checksum);
            for (const auto &snapshot : fetched)
                if (snapshot.binary_only && within(snapshot.source, archive))
                    used_payloads.insert(snapshot.source);
            result.dependencies.push_back(swift(binary.name));
            const auto &headers = slice->second.headers;
            if (!headers.empty() && headers == fs::weakly_canonical(headers) &&
                (headers / "module.modulemap") == fs::weakly_canonical(headers / "module.modulemap") &&
                fs::is_regular_file(headers / "module.modulemap"))
                return headers;
            return fs::path{};
        };
        std::map<std::string, std::size_t> binary_links;
        std::map<fs::path, std::pair<std::size_t, bool>> binary_includes;
        std::set<fs::path> outward_binary_includes;
        std::map<fs::path, std::pair<std::size_t, bool>> inherited_binary_includes;
        std::map<fs::path, bool> implicit_xcframework_headers;
        fs::path implicit_dynamic_framework;
        std::set<fs::path> inherited_implicit_xcframework_headers;
        const auto one_edge_at = [&](const char *key, const std::string &dependency, std::size_t site) {
            const auto edges = target.value(key, Json::array());
            return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
                return !edge.contains("fromDependency") && !edge.contains("fragment") &&
                       edge.value("id", "") == dependency && edge.contains("backtrace") &&
                       edge.at("backtrace").get<std::size_t>() == site;
            }) == 1;
        };
        const auto publishes_binary_headers = [&](const std::string &dependency, std::size_t site) {
            return one_edge_at("compileDependencies", dependency, site) &&
                   one_edge_at("interfaceCompileDependencies", dependency, site) &&
                   one_edge_at("interfaceLinkLibraries", dependency, site);
        };
        std::set<std::size_t> mapped_link_sites, fetch_link_sites;
        std::map<std::string, std::size_t> fetch_direct_link_sites;
        std::set<std::string> fetch_interface_links;
        std::map<fs::path, bool> mapped_includes;
        fs::path system_sqlite_include;
        std::set<std::string> private_interface_links, forwarded_interfaces, forwarded_leaves;
        const auto public_compile = target.value("interfaceCompileDependencies", Json::array());
        std::set<std::string> public_header_dependencies;
        std::set<fs::path> public_header_roots;
        if (o.public_interface_headers) {
            if (id != selected_id || type != "STATIC_LIBRARY" || object_edge ||
                !has_interface_proof(target.at("name").get<std::string>()) || !object_ids.empty())
                fail("--public-interface-headers requires PUBLIC header-only dependencies of a plain static C library or ISO C++17 library.");
            const auto direct_edges = [&](const Json &edges) {
                std::set<std::string> dependencies;
                for (const auto &edge : edges) {
                    if (!edge.contains("id") || edge.contains("fragment") || !is_direct_link(target, edge) ||
                        !dependencies.insert(edge.at("id").get<std::string>()).second)
                        fail("--public-interface-headers requires unique direct PUBLIC INTERFACE links.");
                }
                return dependencies;
            };
            public_header_dependencies = direct_edges(target.value("linkLibraries", Json::array()));
            if (public_header_dependencies.empty() ||
                direct_edges(target.value("interfaceLinkLibraries", Json::array())) != public_header_dependencies ||
                direct_edges(target.value("compileDependencies", Json::array())) != public_header_dependencies ||
                direct_edges(public_compile) != public_header_dependencies)
                fail("--public-interface-headers requires matching direct PUBLIC compile and link dependencies.");
            public_interface_nodes.push_back(target);
            for (const auto &dependency : public_header_dependencies)
                prove_header_only_interface(dependency);
        }
        const auto add_named_binary_link = [&](const Json &imported, const auto &binary,
                                               const std::string &dependency_id, std::size_t site,
                                               bool forwarded) {
            const auto name = imported.at("name").get<std::string>();
            if (!binary_links.emplace(dependency_id, site).second)
                fail("Duplicate mapped binary link: " + name);
            const auto bundle = root / binary.path;
            const auto artifacts = imported.value("artifacts", Json::array());
            if (binary.ios_dynamic_framework || binary.macos_dynamic_framework) {
                const bool public_usage = std::any_of(public_compile.begin(), public_compile.end(),
                    [&](const Json &edge) { return edge.value("id", "") == dependency_id; });
                if ((!mapped_ios && !binary.macos_dynamic_framework) || id != selected_id ||
                    type != "STATIC_LIBRARY" || forwarded || public_usage ||
                    !implicit_dynamic_framework.empty() || artifacts.size() != 1 ||
                    populated(imported, "interfaceIncludes") ||
                    !one_edge_at("compileDependencies", dependency_id, site) ||
                    !one_edge_at("interfaceLinkLibraries", dependency_id, site))
                    fail(std::string("Dynamic XCFramework reuse requires one direct PRIVATE ") +
                         (binary.macos_dynamic_framework ? "macOS" : "iOS") + " framework import: " + name);
                const auto framework = binary.macos_dynamic_framework
                    ? verify_macos_dynamic_bundle(bundle, toolchain.minimum, binary.name)
                    : verify_ios_dynamic_bundle(bundle, apple_platform, ios->minimum, binary.name);
                const fs::path cmake_artifact = artifacts.front().at("path").get<std::string>();
                if (framework != cmake_artifact)
                    fail("CMake framework does not match the selected dynamic XCFramework slice: " + name);
                implicit_dynamic_framework = framework.parent_path();
            } else {
                if (bundle != fs::weakly_canonical(bundle) || !fs::is_regular_file(bundle / "Info.plist") ||
                    artifacts.size() != 1)
                    fail("Expected a staged XCFramework and one CMake archive for: " + name);
                const fs::path archive = artifacts.front().at("path").get<std::string>();
                if (archive != fs::weakly_canonical(archive) || !within(root, archive) ||
                    archive.extension() != ".a" || !fs::is_regular_file(archive))
                    fail("CMake archive must be a canonical static archive inside the staged project: " + name);
                reject_resource_archive(archive);
                auto slice = binary_slices.find(bundle);
                if (slice == binary_slices.end())
                    slice = binary_slices.emplace(bundle, mapped_ios
                        ? read_apple_binary_slice(bundle, apple_platform, binary_arch)
                        : read_macos_binary_slice(bundle, binary_arch)).first;
                if (slice->second.archive.extension() != ".a" ||
                    (within(bundle, archive) && slice->second.archive != archive) ||
                    !archives_match(archive, slice->second.archive))
                    fail("CMake archive does not match the selected XCFramework slice: " + name);
                if (mapped_ios) {
                    const bool has_public_compile_edge = std::any_of(
                        public_compile.begin(), public_compile.end(), [&](const Json &edge) {
                            return edge.value("id", "") == dependency_id;
                        });
                    const bool direct_import =
                        one_edge_at("compileDependencies", dependency_id, site) &&
                        one_edge_at("interfaceLinkLibraries", dependency_id, site) &&
                        (!has_public_compile_edge || publishes_binary_headers(dependency_id, site));
                    // Forwarded links are proved by the PRIVATE INTERFACE classifier.
                    // In this mode require an explicit include path from the leaf.
                    if (imported.at("type") != "STATIC_LIBRARY" ||
                        (forwarded ? !populated(imported, "interfaceIncludes") : !direct_import))
                        fail("iOS binaryTarget mapping requires a proven static import with supported headers: " + name);
                    verify_thin_apple_archive(archive, apple_platform, ios->minimum);
                    const auto module_map = slice->second.headers / "module.modulemap";
                    if (slice->second.headers.empty() || !fs::is_regular_file(module_map) ||
                        module_map != fs::weakly_canonical(module_map))
                        fail("iOS binaryTarget mappings require a regular Headers/module.modulemap: " + name);
                    const auto &headers = slice->second.headers;
                    // For a bundle-valued CMake import, the File API reports the
                    // selected .a, but can put its Headers search path into a
                    // compiler fragment rather than interfaceIncludes.
                    if (archive == slice->second.archive && within(bundle, headers) &&
                        headers == fs::weakly_canonical(headers) && !populated(imported, "interfaceIncludes") &&
                        !implicit_xcframework_headers.emplace(headers,
                            publishes_binary_headers(dependency_id, site)).second)
                        fail("Ambiguous implicit XCFramework headers: " + headers.string());
                } else if (!toolchain.sdk_root.empty()) {
                    verify_thin_apple_archive(archive, apple_platform, macos_minimum);
                }
                for (const auto &include : imported.value("interfaceIncludes", Json::array())) {
                    const fs::path path = include.at("path").get<std::string>();
                    if (path != slice->second.headers || path != fs::weakly_canonical(path) ||
                        include.contains("languages"))
                        fail("Binary mapping requires the archive slice's Headers directory: " + name);
                    const auto module_map = path / "module.modulemap";
                    if (!fs::is_regular_file(module_map) || module_map != fs::weakly_canonical(module_map)) {
                        const auto public_deps = target.value("interfaceCompileDependencies", Json::array());
                        const auto groups = target.value("compileGroups", Json::array());
                        // Only direct PRIVATE links of static C++ libraries can use the
                        // slice's headers textually without publishing a Clang module.
                        const bool private_cxx = !forwarded && binary.url.empty() && type == "STATIC_LIBRARY" &&
                            one_edge_at("compileDependencies", dependency_id, site) &&
                            one_edge_at("interfaceLinkLibraries", dependency_id, site) &&
                            std::none_of(public_deps.begin(), public_deps.end(), [&](const Json &edge) {
                                return edge.value("id", "") == dependency_id;
                            }) &&
                            !groups.empty() &&
                            std::all_of(groups.begin(), groups.end(), [](const Json &group) {
                                return group.value("language", "") == "CXX";
                            });
                        if (!private_cxx ||
                            fs::symlink_status(module_map).type() != fs::file_type::not_found)
                            fail("Binary mapping requires a regular Headers/module.modulemap in the selected XCFramework slice: " + name);
                    }
                    if (!binary_includes.emplace(path, std::make_pair(site, include.value("isSystem", false))).second)
                        fail("Duplicate archive slice Headers directory in binary mapping: " + name);
                    if (!forwarded && publishes_binary_headers(dependency_id, site)) outward_binary_includes.insert(path);
                }
            }
            const auto [used, inserted] = used_binaries.emplace(name, dependency_id);
            auto comparable_binary_name = binary.name;
            if (o.multiple_products || reused_ios_bundle || uses_dynamic_macos_bundle)
                std::transform(comparable_binary_name.begin(), comparable_binary_name.end(),
                               comparable_binary_name.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if ((inserted && !names.insert(comparable_binary_name).second) ||
                (!inserted && used->second != dependency_id))
                fail("Ambiguous or duplicate binary module: " + binary.name);
            if (inserted && !binary.url.empty())
                verify_binary_zip(binary.verification_zip, bundle, binary.checksum);
            result.dependencies.push_back(swift(binary.name));
        };
        for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"}) {
            for (const auto &link : target.value(key, Json::array())) {
                if (link.contains("id")) {
                    const auto dependency_id = link.at("id").get<std::string>();
                    const auto abstract = abstract_entries.find(dependency_id);
                    if (abstract != abstract_entries.end()) {
                        if (public_header_dependencies.count(dependency_id)) continue;
                        if (inferred_archive && id == selected_id && dependency_id == inferred_id) {
                            if (std::string_view(key) != "linkLibraries") {
                                if (!used_raw_links.count(inferred_archive->archive))
                                    fail("Expected the direct link before its inferred archive interface.");
                                continue;
                            }
                            const auto headers = add_raw_binary_link(inferred_archive->archive, inferred_key);
                            if (!forwarded_raw_headers.emplace(headers, link.at("backtrace").get<std::size_t>()).second)
                                fail("Ambiguous inferred archive header root.");
                            continue;
                        }
                        const auto imported = read_reply(reply_file(reply, abstract->second));
                        const auto interface_links = imported.value("interfaceLinkLibraries", Json::array());
                        const bool forwards_compiled_link = std::any_of(interface_links.begin(), interface_links.end(),
                            [&](const Json &edge) {
                                return edge.contains("fragment") || entries.count(edge.value("id", "")) != 0;
                            });
                        if (o.forward_private_interfaces && imported.at("type") == "INTERFACE_LIBRARY" &&
                            !imported.value("imported", false) &&
                            (!o.private_interfaces || forwards_compiled_link)) {
                            const auto name = imported.at("name").get<std::string>();
                            const auto reject = [&] { fail("Unsupported PRIVATE INTERFACE static forwarding: " + name); };
                            if (type != "STATIC_LIBRARY" || object_edge || !object_ids.empty() ||
                                link.contains("fragment") || !is_direct_link(target, link) ||
                                std::any_of(public_compile.begin(), public_compile.end(),
                                            [&](const Json &edge) { return edge.value("id", "") == dependency_id; }))
                                reject();
                            const auto same_edge = [](const Json &edges, const Json &expected) {
                                return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
                                    return edge.contains("id") && edge.at("id") == expected.at("id") &&
                                           edge.contains("backtrace") && edge.at("backtrace") == expected.at("backtrace") &&
                                           !edge.contains("fromDependency") && !edge.contains("fragment");
                                }) == 1;
                            };
                            if (std::string_view(key) == "linkLibraries") {
                                if (!has_interface_proof(name) ||
                                    !same_edge(target.value("compileDependencies", Json::array()), link) ||
                                    !forwarded_interfaces.insert(dependency_id).second)
                                    reject();
                                for (const auto *field : {"artifacts", "archive", "link", "dependencies", "orderDependencies",
                                                          "fileDependencies", "objectDependencies", "sources", "interfaceSources",
                                                          "interfaceSourceIndexes", "compileGroups", "linkLibraries",
                                                          "compileDependencies", "interfaceDefines"})
                                    if (populated(imported, field)) reject();
                                const auto &wrapper_paths = imported.at("paths");
                                const auto wrapper_source = fs::weakly_canonical(cmake_root / wrapper_paths.at("source").get<std::string>());
                                const auto wrapper_build = fs::weakly_canonical(build_root / wrapper_paths.at("build").get<std::string>());
                                if (!within(cmake_root, wrapper_source) || !within(build_root, wrapper_build) ||
                                    within(build_root / "_deps", wrapper_build))
                                    reject();
                                const auto links = imported.value("interfaceLinkLibraries", Json::array());
                                const auto compile = imported.value("interfaceCompileDependencies", Json::array());
                                if (links.size() != 1 || !is_direct_link(imported, links.front()))
                                    reject();
                                if (links.front().contains("fragment") && !links.front().contains("id")) {
                                    if (mapped_ios) reject();
                                    const fs::path archive = links.front().at("fragment").get<std::string>();
                                    const auto raw = raw_binary_paths.find(archive);
                                    const auto includes = imported.value("interfaceIncludes", Json::array());
                                    if (raw == raw_binary_paths.end() || !compile.empty() || includes.size() != 1)
                                        reject();
                                    const auto &include = includes.front();
                                    const auto headers = add_raw_binary_link(raw->first, raw->second);
                                    if (headers.empty() || fs::path(include.at("path").get<std::string>()) != headers ||
                                        include.value("isSystem", false) || include.contains("languages") ||
                                        !forwarded_raw_headers.emplace(headers, link.at("backtrace").get<std::size_t>()).second)
                                        reject();
                                    private_interface_links.insert(dependency_id);
                                    processed_forwarder = true;
                                    continue;
                                }
                                if (populated(imported, "interfaceIncludes") || compile.size() != 1 ||
                                    !links.front().contains("id") || links.front().contains("fragment") ||
                                    !same_edge(compile, links.front()))
                                    reject();
                                const auto leaf = links.front().at("id").get<std::string>();
                                if (direct.count(leaf) || !forwarded_leaves.insert(leaf).second)
                                    reject();
                                const auto abstract_leaf = abstract_entries.find(leaf);
                                if (abstract_leaf != abstract_entries.end()) {
                                    const auto actual = read_reply(reply_file(reply, abstract_leaf->second));
                                    if (!actual.value("imported", false))
                                        reject();
                                    const auto mapped = binaries.find(actual.at("name").get<std::string>());
                                    if (mapped == binaries.end() || !mapped->second.url.empty() ||
                                        actual.at("type") != "STATIC_LIBRARY" || !plain_imported_library(actual))
                                        reject();
                                    add_named_binary_link(actual, mapped->second, leaf,
                                                          link.at("backtrace").get<std::size_t>(), true);
                                    private_interface_links.insert(dependency_id);
                                    processed_forwarder = true;
                                    continue;
                                }
                                if (mapped_ios || !entries.count(leaf)) reject();
                                const auto actual = read_reply(reply_file(reply, entries.at(leaf)));
                                const auto &paths = actual.at("paths");
                                const auto owner = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                const auto output = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                if (actual.at("type") != "STATIC_LIBRARY" || !within(cmake_root, owner) ||
                                    !within(build_root, output) || within(build_root / "_deps", output))
                                    reject();
                                for (const auto *field : {"dependencies", "orderDependencies", "objectDependencies",
                                                          "linkLibraries", "interfaceLinkLibraries", "compileDependencies",
                                                          "interfaceCompileDependencies", "archive"})
                                    if (populated(actual, field)) reject();
                                add_dependency(leaf, analyze(leaf, false));
                                private_interface_links.insert(dependency_id);
                                processed_forwarder = true;
                            } else if (!forwarded_interfaces.count(dependency_id)) {
                                reject();
                            }
                            continue;
                        }
                        if (o.private_interfaces && imported.at("type") == "INTERFACE_LIBRARY" &&
                            !imported.value("imported", false)) {
                            if ((type != "STATIC_LIBRARY" && !fetch_header_executable) ||
                                object_edge || link.contains("fragment") ||
                                !is_direct_link(target, link) ||
                                std::any_of(public_compile.begin(), public_compile.end(),
                                            [&](const Json &edge) { return edge.at("id") == dependency_id; }))
                                fail("Only PRIVATE header-only INTERFACE dependencies are supported: " + dependency_id);
                            if (std::string_view(key) == "linkLibraries") {
                                const auto compile = target.value("compileDependencies", Json::array());
                                if (std::none_of(compile.begin(), compile.end(),
                                                 [&](const Json &edge) { return edge.at("id") == dependency_id; }))
                                    fail("Private INTERFACE link has no evaluated compile edge: " + dependency_id);
                                prove_header_only_interface(dependency_id);
                                if (fetch_header_executable) {
                                    const auto &snapshot = fetched.front();
                                    const auto &paths = imported.at("paths");
                                    const auto source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                    const auto build = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                    const auto includes = imported.value("interfaceIncludes", Json::array());
                                    if (executable_header_link_site || source != snapshot.source || build != snapshot.build ||
                                        includes.size() != 1 || populated(imported, "interfaceLinkLibraries") ||
                                        populated(imported, "interfaceCompileDependencies"))
                                        fail("Expected exactly one direct leaf header-only INTERFACE dependency from FetchContent.");
                                    const auto &include = includes.front();
                                    const fs::path path = include.at("path").get<std::string>();
                                    if (path == source || !within(source, path) || path != fs::weakly_canonical(path) ||
                                        !fs::is_directory(path) || include.value("isSystem", false) || include.contains("languages"))
                                        fail("Fetched executable headers must use one ordinary include subdirectory of their source.");
                                    executable_header_root = path;
                                    executable_header_owner = id;
                                    executable_header_link_site = link.at("backtrace").get<std::size_t>();
                                }
                                private_interface_links.insert(dependency_id);
                            } else if (!private_interface_links.count(dependency_id)) {
                                fail("Private INTERFACE dependency must be directly linked: " + dependency_id);
                            }
                            // The evaluated compile groups already carry these usage requirements.
                            continue;
                        }
                        if (imported.value("imported", false)) {
                            const auto name = imported.at("name").get<std::string>();
                            if (const auto mapping = binaries.find(name); mapping != binaries.end()) {
                                if (!plain_imported_library(imported) ||
                                    ((mapping->second.ios_dynamic_framework || mapping->second.macos_dynamic_framework)
                                         ? imported.at("type") != "SHARED_LIBRARY"
                                      : (imported.at("type") != "STATIC_LIBRARY" && imported.at("type") != "UNKNOWN_LIBRARY")))
                                    fail("A binary-mapped dependency must be a leaf imported static library: " + name);
                                if (std::string_view(key) != "linkLibraries") {
                                    if (!binary_links.count(dependency_id))
                                        fail("Binary mapping requires a direct library link: " + name);
                                    continue;
                                }
                                if (!is_direct_link(target, link))
                                    fail("Binary mapping requires a direct library link: " + name);
                                const auto site = link.at("backtrace").get<std::size_t>();
                                add_named_binary_link(imported, mapping->second, dependency_id, site, false);
                                continue;
                            }
                            if (package_map && id == selected_id && name == package_map->cmake_target) {
                                if (!plain_imported_library(imported))
                                    fail("Mapped CMake target must be a leaf imported library: " + name);
                                if (!mapped_package_id.empty() && mapped_package_id != dependency_id)
                                    fail("Ambiguous mapped CMake target: " + name);
                                if (std::string_view(key) == "linkLibraries") {
                                    if (!is_direct_link(target, link))
                                        fail("Mapped dependency must be linked directly by target_link_libraries: " + name);
                                    mapped_link_sites.insert(link.at("backtrace").get<std::size_t>());
                                }
                                if (mapped_package_id.empty()) {
                                    for (const auto &include : imported.value("interfaceIncludes", Json::array())) {
                                        const fs::path path = include.at("path").get<std::string>();
                                        if (!path.is_absolute() || include.contains("languages"))
                                            fail("Mapped dependency has unsupported public include metadata: " + name);
                                        const auto dir = fs::weakly_canonical(path);
                                        if (within(root, dir) || within(build_root, dir) || !fs::is_directory(dir)
                                            || !mapped_includes.emplace(dir, include.value("isSystem", false)).second)
                                            fail("Mapped dependency has unsupported or ambiguous public include paths: " + name);
                                    }
                                    result.dependencies.push_back(".product(name: " + swift(package_map->product) +
                                                                  ", package: " + swift(package_map->identity) + ")");
                                }
                                mapped_package_id = dependency_id;
                                continue;
                            }
                            if (sqlite_import_name(name) && o.system_sqlite3) {
                                if (object_edge || id != selected_id ||
                                    !is_direct_link(target, link) ||
                                    std::any_of(public_compile.begin(), public_compile.end(),
                                        [&](const Json &edge) { return edge.at("id") == dependency_id; }))
                                    fail("--system-sqlite3 requires a direct PRIVATE SQLite3 dependency.");
                                if (system_sqlite3_id.empty()) {
                                    system_sqlite_include = verify_system_sqlite(
                                        imported, build_root, configuration.at("name").get<std::string>());
                                    libraries.push_back(".linkedLibrary(\"sqlite3\")");
                                    system_sqlite3_id = dependency_id;
                                } else if (system_sqlite3_id != dependency_id) {
                                    fail("--system-sqlite3 found multiple distinct SQLite3 targets.");
                                }
                                continue;
                            }
                            if (name != "ZLIB::ZLIB" || !o.system_zlib || id != selected_id ||
                                !plain_imported_zlib(imported))
                                fail("Unsupported imported CMake dependency: " + name +
                                     (name == "ZLIB::ZLIB" && !o.system_zlib
                                         ? " (select --system-zlib to use the destination toolchain's zlib)." : "."));
                            if (system_zlib_id.empty()) {
                                libraries.push_back(".linkedLibrary(\"z\")");
                                system_zlib_id = dependency_id;
                            } else if (system_zlib_id != dependency_id) {
                                fail("--system-zlib found multiple distinct ZLIB::ZLIB targets.");
                            }
                            continue;
                        }
                    }
                    if (!object_ids.count(dependency_id)) {
                        if (forwarded_leaves.count(dependency_id))
                            fail("A forwarded static library is also linked directly: " + dependency_id);
                        if (has_fetch && dependency_id == selected_id)
                            fail("FetchContent library may not link the selected root.");
                        const auto &source_dep = analyze(dependency_id, false);
                        if (is_fetched && std::none_of(fetched_ids.begin(), fetched_ids.end(),
                            [&](const auto &source) { return source.second == dependency_id; }))
                            fail("A FetchContent library may not link back into project-owned code.");
                        add_dependency(dependency_id, source_dep);
                        if (o.narrow_target_path &&
                            std::string_view(key) == "linkLibraries" && is_direct_link(target, link) &&
                            one_edge_at("compileDependencies", dependency_id, link.at("backtrace").get<std::size_t>()) &&
                            std::none_of(public_compile.begin(), public_compile.end(), [&](const Json &edge) {
                                return edge.value("id", "") == dependency_id;
                            })) {
                            narrow_private_links[id].insert(dependency_id);
                            if (o.export_dependency_headers &&
                                !narrow_private_sites.emplace(std::make_pair(id, dependency_id),
                                                            link.at("backtrace").get<std::size_t>()).second)
                                fail("--narrow-target-path requires an unambiguous direct PRIVATE link.");
                        }
                        if (!binaries.empty() && std::string_view(key) == "linkLibraries" &&
                            is_direct_link(target, link)) {
                            const auto site = link.at("backtrace").get<std::size_t>();
                            if (const auto exported = public_binary_headers.find(dependency_id);
                                exported != public_binary_headers.end() && one_edge_at("compileDependencies", dependency_id, site)) {
                                for (const auto &[path, system] : exported->second) {
                                    if (!inherited_binary_includes.emplace(path, std::make_pair(site, system)).second)
                                        fail("Ambiguous inherited XCFramework headers: " + path.string());
                                    if (publishes_binary_headers(dependency_id, site)) outward_binary_includes.insert(path);
                                }
                            }
                            if (mapped_ios && one_edge_at("compileDependencies", dependency_id, site)) {
                                if (const auto exported = public_implicit_xcframework_headers.find(dependency_id);
                                    exported != public_implicit_xcframework_headers.end()) {
                                    for (const auto &headers : exported->second)
                                        if (!implicit_xcframework_headers.emplace(headers,
                                                publishes_binary_headers(dependency_id, site)).second)
                                            fail("Ambiguous implicit XCFramework headers: " + headers.string());
                                }
                                if (reused_ios_bundle) {
                                    // CMake can emit XCFramework headers from the effective
                                    // link implementation even for a PRIVATE static edge.
                                    // Preserve only paths actually validated in the child.
                                    const auto verified = verified_implicit_xcframework_headers.find(dependency_id);
                                    const auto published = public_implicit_xcframework_headers.find(dependency_id);
                                    if (verified != verified_implicit_xcframework_headers.end()) {
                                        for (const auto &headers : verified->second) {
                                            if (published != public_implicit_xcframework_headers.end() &&
                                                published->second.count(headers))
                                                continue;
                                            if (!implicit_xcframework_headers.emplace(headers, false).second)
                                                fail("Ambiguous implicit XCFramework headers: " + headers.string());
                                            inherited_implicit_xcframework_headers.insert(headers);
                                        }
                                    }
                                }
                            }
                        }
                        if (has_fetch && std::string_view(key) == "linkLibraries") {
                            if (!is_direct_link(target, link))
                                fail("FetchContent dependency must be linked directly by target_link_libraries.");
                            if (!fetch_link_graph[id].insert(dependency_id).second)
                                fail("Duplicate direct FetchContent link: " + dependency_id);
                            const auto site = link.at("backtrace").get<std::size_t>();
                            fetch_direct_link_sites.emplace(dependency_id, site);
                            if (id == selected_id && !o.fetch_generated_headers.empty())
                                fetch_link_sites.insert(site);
                        } else if (has_fetch) {
                            fetch_interface_links.insert(dependency_id);
                        }
                    }
                    continue;
                }
                if (o.executable || result.executable) fail("Executable conversion requires an in-tree static dependency.");
                const auto lib = link.value("fragment", "");
                if (const auto raw = raw_binary_paths.find(fs::path(lib)); raw != raw_binary_paths.end()) {
                    const auto &key_name = raw->second;
                    if (std::string_view(key) != "linkLibraries") {
                        if (!used_raw_links.count(raw->first)) fail("A file: binary mapping requires a direct library link.");
                        continue;
                    }
                    if (!is_direct_link(target, link))
                        fail("A file: binary mapping requires a unique direct library link.");
                    const auto headers = add_raw_binary_link(raw->first, key_name);
                    if (!headers.empty()) raw_bundle_headers.insert(headers);
                    continue;
                }
                // CMake preserves the -l spelling when given directly in target_link_libraries.
                const auto system_library = lib == "-lm" ? "m"
#if defined(__linux__)
                    : lib == "-ldl" ? "dl"
#endif
                    : lib;
                if (system_library != "m"
#if defined(__linux__)
                    && system_library != "dl"
#endif
                ) fail("Unsupported link relationship: " + link.dump());
                const auto setting = ".linkedLibrary(" + swift(system_library) + ")";
                if (std::find(libraries.begin(), libraries.end(), setting) == libraries.end())
                    libraries.push_back(setting);
            }
        }
        if (has_fetch)
            for (const auto &dependency_id : fetch_interface_links)
                if (fetch_link_graph[id].count(dependency_id) == 0)
                    fail("FetchContent interface-only dependency is not a proven direct link.");
        if (package_map && id == selected_id && (mapped_package_id.empty() || mapped_link_sites.empty()))
            fail("Selected CMake target does not directly link the mapped import: " + package_map->cmake_target);
        if (!ignored_utilities.empty())
            for (const auto *key : {"compileDependencies", "interfaceCompileDependencies"})
                for (const auto &edge : target.value(key, Json::array()))
                    if (ignored_utilities.count(edge.at("id").get<std::string>()))
                        fail("Prebuilt header utility may not also be a compile dependency.");
        if (package_map || !binaries.empty() || has_fetch) {
            for (const auto *key : {"compileDependencies", "interfaceCompileDependencies"}) {
                for (const auto &edge : target.value(key, Json::array())) {
                    const auto dependency_id = edge.at("id").get<std::string>();
                    if (inferred_archive && id == selected_id && dependency_id == inferred_id &&
                        std::string_view(key) == "compileDependencies" && used_raw_links.count(inferred_archive->archive))
                        continue;
                    if (object_ids.count(dependency_id) || result.reachable.count(dependency_id) || binary_links.count(dependency_id)
                        || (std::string_view(key) == "compileDependencies" && private_interface_links.count(dependency_id))
                        || (id == selected_id && dependency_id == mapped_package_id)) continue;
                    fail("Unsupported compile-only dependency in explicit dependency mode: " + dependency_id);
                }
            }
        }
        for (const auto &entry : target.value("dependencies", Json::array())) {
            const auto dependency_id = entry.at("id").get<std::string>();
            if (result.reachable.count(dependency_id) == 0 && !ignored_utilities.count(dependency_id) &&
                !forwarded_interfaces.count(dependency_id))
                fail("Unsupported non-link build dependency: " + dependency_id);
        }
        if (result.executable && !o.multiple_products)
            validate_executable_link(target, build_root, generator, result.executable_archive_chain);
        for (const auto &source : target.at("sources")) {
            const auto file = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
            if (source.value("isGenerated", false) && !source.contains("compileGroupIndex") &&
                pending_objects.erase(file) == 1) continue;
            if (file.extension() == ".o" || file.extension() == ".obj")
                fail("Unowned object file is not supported: " + file.string());
            const bool owned_header = origin && !source.contains("compileGroupIndex") &&
                !fetch_generated_include.empty() && file.parent_path() == origin->build &&
                std::find(o.fetch_generated_headers.begin(), o.fetch_generated_headers.end(),
                          file.filename().string()) != o.fetch_generated_headers.end();
            if ((source.value("isGenerated", false) || within(build_root, file)) &&
                !owned_header && approved_headers.count(file) == 0 && staged_sources.count(file) == 0)
                fail("Generated input is not an explicitly staged header or C source: " + file.string());
        }
        if (!pending_objects.empty())
            fail("Missing generated source entry for object artifact: " + pending_objects.begin()->string());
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
        const bool mixed = groups.size() == 2 &&
            ((groups.at(0).value("language", "") == "C" && groups.at(1).value("language", "") == "CXX") ||
             (groups.at(0).value("language", "") == "CXX" && groups.at(1).value("language", "") == "C"));
        if (groups.size() != 1 && !mixed)
            fail("Expected one C or C++ compile group, or one of each.");
        if (mixed &&
            (type != "STATIC_LIBRARY" || id != selected_id || object_edge || !object_ids.empty() ||
             !result.dependencies.empty() || !result.libraries.empty() ||
             populated(target, "compileDependencies") || populated(target, "interfaceCompileDependencies") ||
             populated(target, "orderDependencies") ||
             (o.headers.empty() && !export_headers) || o.private_interfaces || o.public_interface_headers ||
             o.system_zlib || !o.package_map.empty() || has_fetch ||
             !o.resources.empty() || !o.configured_resources.empty() ||
             !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty()))
            fail("Mixed C/C++ currently requires a standalone static library with --headers or --export-header.");

        std::optional<Strings> first_group_settings;
        for (const auto &group : groups) {
            if (mixed) result.settings.clear();
            std::set<fs::path> used_archive_headers;
            for (const auto &file : required_prebuilt_headers) {
                const auto includes = group.value("includes", Json::array());
                const bool exposed = std::any_of(includes.begin(), includes.end(), [&](const Json &include) {
                    const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
                    return within(root, dir) && within(dir, file) && !include.value("isSystem", false);
                });
                if (!exposed || file != fs::weakly_canonical(file) || !fs::is_regular_file(file))
                    fail("Prebuilt header must remain in an evaluated include directory of its direct consumer.");
            }
            const auto language = group.at("language").get<std::string>();
            if (o.public_interface_headers)
                public_header_roots = validate_public_interface_exports(public_interface_nodes, root, build_root, exports,
                                                                         language == "CXX");
            if (language != "C" && language != "CXX") fail("Expected a C or C++ compile group.");
            if (result.executable && target.at("link").value("language", "") != language)
                fail("Executable CMake linker language must match its compile language.");
            const bool is_cxx = language == "CXX";
            result.cxx = result.cxx || is_cxx;
            for (const auto *key : {"precompileHeaders", "sysroot"})
                if (populated(group, key)) fail(std::string("Unsupported compiler setting: ") + key);
            const auto standard = group.value("languageStandard", Json::object()).value("standard", "");
            validate_compile_standard(is_cxx, standard, result.name);
            Strings flags;
            std::map<std::string, std::size_t> implicit_header_tokens;
            bool used_dynamic_search_path = false;
            for (const auto &fragment : group.value("compileCommandFragments", Json::array())) {
                auto tokens = split_flags(fragment.at("fragment").get<std::string>());
                if (!implicit_dynamic_framework.empty()) {
                    for (std::size_t index = 0; index < tokens.size();) {
                        if (tokens[index] != "-iframework") {
                            ++index;
                            continue;
                        }
                        if (used_dynamic_search_path || fragment.contains("backtrace") ||
                            index + 1 == tokens.size() || tokens[index + 1] != implicit_dynamic_framework.string())
                            fail("Unexpected compiler framework path for the selected dynamic XCFramework.");
                        used_dynamic_search_path = true;
                        tokens.erase(tokens.begin() + index, tokens.begin() + index + 2);
                    }
                    for (const auto &token : tokens)
                        if (token.rfind("-F", 0) == 0 || token.rfind("-iframework", 0) == 0)
                            fail("Unexpected alternate compiler framework path next to the selected dynamic XCFramework.");
                }
                if (!fragment.contains("backtrace") && !inherited_implicit_xcframework_headers.empty()) {
                    for (const auto &token : tokens)
                        if (token.rfind("-I/", 0) == 0) ++implicit_header_tokens[token];
                }
                flags.insert(flags.end(), tokens.begin(), tokens.end());
            }
            if (!implicit_dynamic_framework.empty() && !used_dynamic_search_path)
                fail("The selected dynamic XCFramework has no evaluated compiler framework search path.");
            if (ios) strip_verified_ios_flags(flags, ios->sdk_root, ios->minimum, ios->simulator);
            else if (!toolchain.sdk_root.empty())
                strip_verified_macos_toolchain_flags(flags, toolchain.sdk_root, toolchain.minimum);
            else strip_native_arch(flags);
            const auto dialect = consume_compile_standard(flags, is_cxx, standard, result.name);
            if (is_cxx) {
                if (o.public_interface_headers && dialect != "cxx17")
                    fail("--public-interface-headers currently requires ISO C++17 for C++ sources.");
                if (!cxx_standard.empty() && cxx_standard != dialect)
                    fail("SwiftPM requires a single C++ standard and dialect across this package.");
                cxx_standard = dialect;
            } else {
                c_dialects.insert(dialect);
            }
            Strings definitions;
            for (const auto &entry : group.value("defines", Json::array()))
                definitions.push_back(entry.at("define").get<std::string>());
            consume_definition_flags(flags, definitions);
            if (o.public_interface_headers && !definitions.empty())
                fail("--public-interface-headers cannot translate compile definitions.");
            if (!implicit_xcframework_headers.empty()) {
                std::set<fs::path> used_headers;
                flags.erase(std::remove_if(flags.begin(), flags.end(), [&](const std::string &flag) {
                    if (flag.rfind("-I/", 0) != 0) return false;
                    const fs::path headers = flag.substr(2);
                    const auto proven = implicit_xcframework_headers.find(headers);
                    if (proven == implicit_xcframework_headers.end() || flag != "-I" + proven->first.string())
                        return false;
                    reject_exclusion(headers, "XCFramework header search directory");
                    if (!used_headers.insert(headers).second || binary_includes.count(headers) ||
                        inherited_binary_includes.count(headers))
                        fail("Ambiguous implicit XCFramework headers: " + headers.string());
                    if (inherited_implicit_xcframework_headers.count(headers) &&
                        implicit_header_tokens[flag] != 1)
                        fail("Cannot prove inherited XCFramework compiler flag for " + result.name + ": " + flag);
                    if (reused_ios_bundle) verified_implicit_xcframework_headers[id].insert(headers);
                    if (proven->second) public_implicit_xcframework_headers[id].insert(headers);
                    // SwiftPM supplies these same headers through the verified binaryTarget.
                    return true;
                }), flags.end());
            }
            const auto unsupported = unmapped_compile_flags(flags, o.omit, o.omit_standard_flags);
            if (!unsupported.empty())
                fail("Unmapped compiler flags: " + join(unsupported) + " (target " + result.name + ")");
            if (!flags.empty()) std::cerr << "Explicitly omitted compiler flags: " << join(flags) << '\n';

            auto &sources = result.sources;
            auto &settings = result.settings;
            for (const auto &position : group.at("sourceIndexes")) {
                const auto &entry = target.at("sources").at(position.get<std::size_t>());
                auto path = fs::weakly_canonical(cmake_root / entry.at("path").get<std::string>());
                if (const auto staged = staged_sources.find(path); staged != staged_sources.end()) {
                    used_generated_sources.insert(path);
                    path = staged->second;
                }
                const auto extension = path.extension();
                const bool valid_extension = is_cxx ?
                    (extension == ".cc" || extension == ".cpp" || extension == ".cxx") : extension == ".c";
                if (!within(root, path) || !valid_extension || !fs::is_regular_file(path))
                    fail("Expected a supported source file inside the project: " + path.string());
                for (const auto &snapshot : fetched) {
                    if ((origin == &snapshot) != within(snapshot.source, path))
                        fail("Parent and FetchContent libraries must compile only their own source files: " + path.string());
                }
                reject_exclusion(path, "compiled source");
                const auto source = path.lexically_relative(root).generic_string();
                if (!converted_sources.insert(source).second)
                    fail("Overlapping source files across linked targets: " + source);
                sources.push_back(swift(source));
                if (o.narrow_target_path) result.source_inputs.emplace_back(source);
            }
            if (o.public_interface_headers) {
                std::set<fs::path> includes;
                for (const auto &include : group.value("includes", Json::array())) {
                    const fs::path path = include.at("path").get<std::string>();
                    if (include.value("isSystem", false) || !includes.insert(path).second)
                        fail("--public-interface-headers requires ordinary compile include roots.");
                }
                if (includes != public_header_roots)
                    fail("--public-interface-headers requires exactly its public roots on the compile command.");
            }
            for (const auto &include : group.value("includes", Json::array())) {
                auto path = fs::weakly_canonical(include.at("path").get<std::string>());
                reject_exclusion(path, "header search directory");
                if (!system_sqlite_include.empty() && path == system_sqlite_include &&
                    include.value("isSystem", false) && !include.contains("languages")) continue;
                const auto match_binary_include = [&](const auto &includes) {
                    const auto match = includes.find(path);
                    return match != includes.end() && include.contains("backtrace") &&
                           match->second.first == include.at("backtrace").get<std::size_t>() &&
                           include.value("isSystem", false) == match->second.second;
                };
                if (const bool inherited = match_binary_include(inherited_binary_includes);
                    match_binary_include(binary_includes) || inherited) {
                    const bool exact = fs::path(include.at("path").get<std::string>()) == path &&
                                       !include.contains("languages");
                    if ((inherited && !exact) ||
                        (inherited_binary_includes.count(path) && binary_includes.count(path)))
                        fail("Ambiguous or noncanonical inherited XCFramework include: " + path.string());
                    if (exact && outward_binary_includes.count(path))
                        public_binary_headers[id].emplace(path, include.value("isSystem", false));
                    continue;
                }
                if (const auto forwarded = forwarded_raw_headers.find(path); forwarded != forwarded_raw_headers.end()) {
                    if (fs::path(include.at("path").get<std::string>()) != path || include.value("isSystem", false) ||
                        include.contains("languages") || !include.contains("backtrace") ||
                        include.at("backtrace").get<std::size_t>() != forwarded->second ||
                        raw_bundle_headers.count(path) || binary_includes.count(path) || inherited_binary_includes.count(path))
                        fail("Forwarded XCFramework headers must come from the proven PRIVATE INTERFACE link.");
                    used_forwarded_raw_headers.insert(path);
                    if (inferred_archive && path == inferred_archive->headers_root) used_archive_headers.insert(path);
                    continue;
                }
                if (raw_bundle_headers.count(path) && !include.value("isSystem", false) &&
                    fs::path(include.at("path").get<std::string>()) == path &&
                    include.contains("backtrace")) {
                    const auto &trace = target.at("backtraceGraph");
                    const auto &node = trace.at("nodes").at(include.at("backtrace").get<std::size_t>());
                    if (node.contains("command") &&
                        trace.at("commands").at(node.at("command").get<std::size_t>()) == "target_include_directories") {
                        if (required_archive_headers.count(path)) used_archive_headers.insert(path);
                        continue;
                    }
                }
                if (std::any_of(binaries.begin(), binaries.end(), [&](const auto &entry) {
                    return within(root / entry.second.path, path);
                })) fail("XCFramework headers must come from a proven direct CMake link.");
                if (const auto mapped = mapped_includes.find(path); mapped != mapped_includes.end() &&
                    include.contains("backtrace") && mapped_link_sites.count(include.at("backtrace").get<std::size_t>()) &&
                    include.value("isSystem", false) == mapped->second) continue;
                if (!fetch_generated_include.empty() && path == fetched.front().build) {
                    if (fs::path(include.at("path").get<std::string>()) != path ||
                        include.value("isSystem", false) ||
                        (!is_fetched && (!include.contains("backtrace") ||
                            !fetch_link_sites.count(include.at("backtrace").get<std::size_t>()))))
                        fail("FetchContent generated include must belong to its owner or a proven direct link.");
                    if (is_fetched) fetch_generated_used_by_owner = true;
                    path = fetch_generated_include;
                }
                if (within(build_root, path)) {
                    const auto was_staged = std::any_of(approved_headers.begin(), approved_headers.end(),
                                                        [&](const fs::path &file) { return within(path, file); });
                    const auto has_generated_c = std::any_of(staged_sources.begin(), staged_sources.end(),
                        [&](const auto &entry) { return within(path, entry.first); });
                    if (!was_staged && !has_generated_c)
                        fail("Build includes require an explicitly staged header or C source.");
                    path = (root / path.lexically_relative(build_root)).lexically_normal();
                }
                if (fetch_header_executable && (within(fetched.front().source, path) || within(path, fetched.front().source))) {
                    if (id != executable_header_owner || executable_header_used || path != executable_header_root ||
                        !executable_header_link_site ||
                        fs::path(include.at("path").get<std::string>()) != path ||
                        !include.contains("backtrace") || include.at("backtrace") != *executable_header_link_site ||
                        include.value("isSystem", false) || include.contains("languages"))
                        fail("Fetched executable includes must come from the proven direct header-only dependency.");
                    executable_header_used = true;
                }
                if (origin && fetched.size() > 1 && !within(origin->source, path)) {
                    const auto proven_public_include = [&] {
                        const fs::path raw = include.at("path").get<std::string>();
                        if (raw != path || include.value("isSystem", false) || !include.contains("backtrace"))
                            return false;
                        for (const auto &snapshot : fetched) {
                            if (!within(snapshot.source, path)) continue;
                            const auto owner = fetched_ids.find(snapshot.source);
                            if (owner == fetched_ids.end()) return false;
                            const auto site = fetch_direct_link_sites.find(owner->second);
                            if (site == fetch_direct_link_sites.end() ||
                                site->second != include.at("backtrace").get<std::size_t>()) return false;
                            const auto producer = read_reply(reply_file(reply, entries.at(owner->second)));
                            for (const auto &published : producer.value("interfaceIncludes", Json::array())) {
                                if (!published.value("isSystem", false) && !published.contains("languages") &&
                                    fs::path(published.at("path").get<std::string>()) == path) return true;
                            }
                            return false;
                        }
                        return false;
                    };
                    if (!proven_public_include())
                        fail("Cross-FetchContent include requires a public source directory from a proven direct link: " +
                             path.string());
                }
                if (include.value("isSystem", false) || !within(root, path))
                    fail("External or system include directories are not supported.");
                const auto relative_include = path.lexically_relative(root).generic_string();
                if (!fs::exists(path))
                    fail("Include directory does not exist for " + result.name + ": " + relative_include);
                if (!fs::is_directory(path))
                    fail("Include path is not a directory for " + result.name + ": " + relative_include);
                if (result.executable || path != result.headers) {
                    const auto setting = ".headerSearchPath(" + swift(relative_include) + ")";
                    if (o.narrow_target_path) result.include_settings.emplace(setting, relative_include);
                    if (std::find(settings.begin(), settings.end(), setting) == settings.end())
                        settings.push_back(setting);
                }
            }
            if (used_archive_headers != required_archive_headers)
                fail("archiveHeaders must match a direct private CMake include directory.");
            static const CompileDefinitionEdits no_definition_edits;
            const auto defines = render_compile_definitions(
                definitions, id == selected_id ? o.compile_definition_edits : no_definition_edits,
                result.name, edited_definitions);
            settings.insert(settings.end(), defines.begin(), defines.end());
            if (mixed) {
                if (!first_group_settings) first_group_settings = result.settings;
                else if (*first_group_settings != result.settings)
                    fail("SwiftPM cannot preserve different compile definitions or include paths for C and C++ in one target.");
            }
        }
        if (used_forwarded_raw_headers.size() != forwarded_raw_headers.size())
            fail("Forwarded XCFramework headers were not present in the evaluated compile groups.");
        auto &sources = result.sources;
        if (sources.empty()) fail("No C or C++ sources found.");
        if (object_edge && sources.size() != result.object_artifacts.size())
            fail("Object artifact count does not match its compiled source count: " + result.name);
        std::sort(sources.begin(), sources.end());

        if (o.multiple_products || o.narrow_target_path) direct_dependencies.emplace(id, std::move(direct));
        active_path.pop_back();
        active.erase(id);
        return converted.emplace(id, std::move(result)).first->second;
    };

    Strings product_ids;
    if (o.multiple_products) {
        for (const auto &[name, id] : available_products)
            if (selected_products.count(id)) {
                try {
                    analyze(id, false);
                } catch (const std::exception &error) {
                    fail("Cannot convert product " + name + ": " + error.what());
                }
                product_ids.push_back(id);
            }
        for (const auto &id : product_ids) {
            if (!converted.at(id).executable) continue;
            std::vector<fs::path> archives;
            auto next = id;
            while (!direct_dependencies.at(next).empty()) {
                const auto &links = direct_dependencies.at(next);
                if (links.size() != 1 || archives.size() == 2)
                    fail("Executable static dependencies must form one chain of at most two libraries: " +
                         converted.at(id).name);
                next = *links.begin();
                const auto dependency = read_reply(reply_file(reply, entries.at(next)));
                if (dependency.at("type") != "STATIC_LIBRARY" || populated(dependency, "archive") ||
                    populated(dependency, "objectDependencies"))
                    fail("Executable dependencies must be ordinary in-tree static libraries.");
                const auto archive = read_static_archive(dependency, build_root);
                if (std::find(archives.begin(), archives.end(), archive) != archives.end())
                    fail("Multiple executable dependencies claim the same archive.");
                archives.push_back(archive);
            }
            validate_executable_link(read_reply(reply_file(reply, entries.at(id))), build_root, generator, archives);
        }
    }
    const auto &primary = analyze(selected_id, false);
    std::set<std::string> public_roots = o.multiple_products ? selected_products
        : std::set<std::string>{selected_id};
    std::set<std::string> public_dependency_headers;
    std::map<std::string, std::map<fs::path, fs::path>> staged_public_headers;
    const std::string umbrella_name = "_cmake2spm_umbrella.h";
    std::map<std::string, fs::path> original_public_headers;
    SourceHeaderLinkSites public_source_links;
    std::map<std::string, ScopedPrivateHeaderNode> private_nodes;
    std::map<std::string, std::map<fs::path, fs::path>> private_headers;
    std::map<fs::path, fs::path> private_copies;
    std::set<fs::path> private_parents;
    std::set<std::string> selected_private_leaves;
    std::map<std::string, std::string> private_product_facades;
    const auto private_product_directory = root / "SwiftPMPrivateProducts";
    if (o.export_dependency_headers) {
        Strings pending(public_roots.begin(), public_roots.end());
        std::set<fs::path> roots;
        for (const auto &id : public_roots) {
            const auto &node = converted.at(id);
            if (node.dynamic || node.executable || !node.object_artifacts.empty())
                fail("--export-dependency-headers requires a local static library.");
            if (o.multiple_products && node.cxx != primary.cxx)
                fail("Multiple-product PUBLIC header export requires all selected libraries to use the same language.");
            if (o.multiple_products && within(auxiliary, node.headers))
                fail("Each selected PUBLIC product must declare its own public include directory: " + node.name);
            roots.insert(node.headers);
        }
        while (!pending.empty()) {
            const auto caller_id = std::move(pending.back());
            pending.pop_back();
            const auto caller = read_reply(reply_file(reply, entries.at(caller_id)));
            for (const auto &link : caller.value("linkLibraries", Json::array())) {
                if (!link.contains("id") || link.contains("fragment") || !is_direct_link(caller, link))
                    continue;
                const auto id = link.at("id").get<std::string>();
                const auto own_edge = [&](const char *key) {
                    const auto edges = caller.value(key, Json::array());
                    return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
                        return !edge.contains("fragment") && !edge.contains("fromDependency") &&
                               edge.value("id", "") == id && edge.contains("backtrace") &&
                               edge.at("backtrace") == link.at("backtrace");
                    }) == 1;
                };
                if (!own_edge("compileDependencies") || !own_edge("interfaceLinkLibraries") ||
                    !own_edge("interfaceCompileDependencies"))
                    continue;
                // The analyzed target already retains this proven binary edge. Its headers
                // belong to the binary target, never to a staged source module.
                if (abstract_entries.count(id) &&
                    std::any_of(used_binaries.begin(), used_binaries.end(),
                                [&](const auto &mapping) { return mapping.second == id; }))
                    continue;
                const auto dependency = converted.find(id);
                if (dependency == converted.end() || !converted.at(caller_id).reachable.count(id) ||
                    dependency->second.dynamic || dependency->second.executable ||
                    !dependency->second.object_artifacts.empty())
                    fail("Unsupported PUBLIC dependency for header export: " + id);
                if (o.narrow_target_path &&
                    !public_source_links.emplace(std::make_pair(caller_id, id),
                                                 link.at("backtrace").get<std::size_t>()).second)
                    fail("--narrow-target-path requires an unambiguous direct PUBLIC link.");
                // A selected dependency is already a public root, with its own validated
                // include directory and a pending visit. Retain the proven edge above
                // without copying its headers or accounting for its target twice.
                if (public_roots.count(id)) continue;
                if (!public_dependency_headers.insert(id).second) continue;
                const auto info = read_reply(reply_file(reply, entries.at(id)));
                const auto include = read_public_include(info, root, build_root);
                if (within(auxiliary, include))
                    fail("PUBLIC dependency headers cannot use SwiftPMHeaders.");
                for (const auto &other : roots)
                    if (within(other, include) || within(include, other))
                        fail("PUBLIC dependency header roots must be disjoint: " + include.string());
                roots.insert(include);
                dependency->second.headers = include;
                pending.push_back(id);
            }
        }
        if (public_dependency_headers.empty() && public_source_links.empty())
            fail("No direct PUBLIC CMake link with publishable dependency headers was found.");
        // Separate selected C implementation leaves from the public graph. Other
        // products must retain their PRIVATE edges, even when those leaves are
        // also independently available as products.
        if (o.multiple_products && o.narrow_target_path && !primary.cxx &&
            std::any_of(narrow_private_sites.begin(), narrow_private_sites.end(),
                        [&](const auto &entry) { return public_roots.count(entry.first.second); })) {
            selected_private_leaves = selected_private_source_leaves(
                direct_dependencies, public_source_links, narrow_private_sites, public_roots);
            for (const auto &id : selected_private_leaves) {
                public_roots.erase(id);
                roots.erase(converted.at(id).headers);
            }
        }
        auto public_targets = public_dependency_headers;
        public_targets.insert(public_roots.begin(), public_roots.end());
        std::map<std::string, fs::path> global_header_paths;
        const auto collect = [&](const fs::path &include, auto &headers) {
            for (const auto &entry : fs::recursive_directory_iterator(include)) {
                const auto path = entry.path();
                const auto rel = path.lexically_relative(include);
                if (entry.is_symlink() || (!entry.is_directory() && !entry.is_regular_file()) ||
                    !std::regex_match(rel.generic_string(), std::regex("[A-Za-z0-9_./+-]+")))
                    fail("Unsupported file in PUBLIC dependency headers: " + path.string());
                if (entry.is_directory()) continue;
                if (!header_extension(path))
                    fail("PUBLIC dependency include roots must contain only headers: " + path.string());
                auto folded = rel.generic_string();
                std::transform(folded.begin(), folded.end(), folded.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (folded == umbrella_name || !global_header_paths.emplace(folded, path).second)
                    fail("Conflicting public header path: " + rel.generic_string());
                headers.emplace(rel, path);
            }
        };
        for (const auto &id : public_targets) {
            auto &node = converted.at(id);
            if (within(auxiliary, node.headers))
                fail("Public headers cannot use SwiftPMHeaders.");
            auto &headers = staged_public_headers[id];
            collect(node.headers, headers);
            if (headers.empty()) fail("No public headers found for " + node.name);
            if (o.narrow_target_path) original_public_headers.emplace(id, node.headers);
            node.headers = auxiliary / node.name;
        }
        if (o.narrow_target_path && converted.size() != public_targets.size()) {
            try {
                private_nodes = plan_scoped_private_header_nodes_for_roots(
                    direct_dependencies, public_source_links, narrow_private_sites, public_roots);
            } catch (const std::exception &error) {
                fail(std::string(primary.cxx ? "--narrow-target-path requires a graph of local PUBLIC C++ source dependencies "
                                             : "--narrow-target-path requires a graph of local PUBLIC C source dependencies ") +
                     "with only proven, separately scoped PRIVATE dependencies: " + error.what());
            }
            for (const auto &[id, provenance] : private_nodes) {
                auto &node = converted.at(id);
                if (node.cxx != primary.cxx || node.dynamic || node.executable || !node.object_artifacts.empty())
                    fail("A scoped PRIVATE header dependency must be an ordinary local static library in the same language: " +
                         node.name);
                const auto include = read_public_include(read_reply(reply_file(reply, entries.at(id))), root, build_root);
                if (within(auxiliary, include))
                    fail("PRIVATE header roots cannot use SwiftPMHeaders.");
                for (const auto &other : roots)
                    if (within(other, include) || within(include, other))
                        fail("PRIVATE header roots must be disjoint: " + include.string());
                roots.insert(include);
                auto &headers = private_headers[id];
                collect(include, headers);
                if (headers.empty()) fail("No private headers found for " + node.name);
                original_public_headers.emplace(id, include);
                node.headers = include;
            }
        }
    }
    for (const auto &[name, replacement] : o.compile_definition_edits)
        if (!edited_definitions.count(name))
            fail("Compile definition not found on CMake target " + o.target + ": " + name);
    if (o.forward_private_interfaces && !processed_forwarder)
        fail("No proven PRIVATE INTERFACE static forwarding target was used.");
    if (used_header_utilities.size() != supplied_headers.size())
        fail("An explicitly named prebuilt-header utility has no verified order-only dependency.");
    if ((uses_dynamic_ios_bundle || uses_dynamic_macos_bundle) && converted.size() != 1)
        fail("Automatic dynamic XCFramework reuse currently supports one static source target.");
    if (used_binaries.size() != binaries.size()) fail("--package-map contains an unused binaryTarget mapping.");
    if (!o.fetch_generated_headers.empty() && !fetch_generated_used_by_owner)
        fail("The FetchContent target does not compile with its generated header directory.");
    if (fetch_header_executable) {
        if (!executable_header_used || converted.size() > 2)
            fail("The executable must use one proven header-only FetchContent dependency and at most one local static library.");
    } else if (has_fetch) {
        std::set<std::string> reached;
        Strings pending{selected_id};
        while (!pending.empty()) {
            const auto next = std::move(pending.back());
            pending.pop_back();
            if (!reached.insert(next).second) continue;
            if (const auto links = fetch_link_graph.find(next); links != fetch_link_graph.end())
                pending.insert(pending.end(), links->second.begin(), links->second.end());
        }
        for (const auto &snapshot : fetched)
            if (snapshot.binary_only && !used_payloads.count(snapshot.source))
                fail("Selected library must reach a direct archive link for each mapped FetchContent binary payload.");
        if (fetched_ids.size() + used_payloads.size() != fetched.size() || converted.size() != reached.size())
            fail(fetched.size() == 1
                ? "Selected library must reach exactly one static target from the declared FetchContent source."
                : o.auto_fetchcontent
                    ? "Selected library must reach exactly one static target per acquired FetchContent source."
                    : "Selected library must reach exactly one static target per supplied FetchContent source.");
    }
    for (const auto &[file, destination] : staged_sources)
        if (!used_generated_sources.count(file))
            fail("Generated C source is not compiled by the selected target graph: " +
                 destination.lexically_relative(root).generic_string());
    if (c_dialects.size() > 1) {
        if (c_dialects.count("") != 0)
            fail("SwiftPM uses a package-wide C standard; cannot mix explicit and implicit C modes.");
        fail("SwiftPM requires a single C dialect across this package.");
    }
    const auto c_dialect = c_dialects.empty() ? std::string{} : *c_dialects.begin();
    if (generate_module && primary.cxx) modulemap.insert(modulemap.find('\n') + 1, "  requires cplusplus\n");
    if (o.system_sqlite3 && (system_sqlite3_id.empty() || primary.cxx))
        fail("--system-sqlite3 requires a standalone C library that links SQLite3 privately.");
    if (o.system_zlib && system_zlib_id.empty())
        fail("--system-zlib was specified but the selected library does not link an imported ZLIB::ZLIB.");
    const bool narrow_public_graph = o.narrow_target_path && o.export_dependency_headers;
    const bool narrow_public_cxx = narrow_public_graph && primary.cxx;
    std::set<std::string> narrow_hidden_targets;
    if (o.narrow_target_path && !narrow_public_graph &&
        converted.size() > (o.multiple_products ? product_ids.size() : 1)) {
        // analyze() already rejects cycles and evaluates one target per dependency ID.
        // Generic CMake build dependencies can include the transitive link closure.
        // Narrow only when each emitted SwiftPM edge matches a proven PRIVATE link.
        const std::set<std::string> roots = o.multiple_products ? selected_products
            : std::set<std::string>{selected_id};
        auto reachable = roots;
        for (const auto &id : roots) {
            const auto &published = converted.at(id);
            reachable.insert(published.reachable.begin(), published.reachable.end());
        }
        const bool proven = reachable.size() == converted.size() &&
            std::all_of(converted.begin(), converted.end(), [&](const auto &entry) {
                const auto &[id, target] = entry;
                const auto &links = narrow_private_links[id];
                return reachable.count(id) != 0 && direct_dependencies.at(id) == links &&
                    target.dependencies.size() == links.size() &&
                    std::all_of(links.begin(), links.end(), [&](const auto &dependency) {
                        return converted.count(dependency) != 0;
                    });
            });
        if (proven)
            for (const auto &id : reachable)
                if (roots.count(id) == 0) narrow_hidden_targets.insert(id);
    }
    const bool narrow_hidden_graph = !narrow_hidden_targets.empty();
    if (narrow_hidden_graph) {
        std::set<fs::path> module_names;
        for (const auto &[id, target] : converted)
            if (!module_names.insert(portable_key(target.name)).second)
                fail("--narrow-target-path requires distinct target names ignoring case: " + target.name);
    }
    std::map<fs::path, fs::path> narrow_header_parents;
    std::map<fs::path, std::string> narrow_module_maps;
    const bool needs_auxiliary = !narrow_public_graph && (o.multiple_products
        ? std::any_of(converted.begin(), converted.end(), [&](const auto &entry) {
              return !entry.second.executable && narrow_hidden_targets.count(entry.first) == 0 &&
                     entry.second.headers.parent_path() == auxiliary;
          })
        : generate_module || export_headers || (converted.size() > 1 && !narrow_hidden_graph));
    if (!o.print_manifest && needs_auxiliary && exists_any(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    if (resource_plan) {
        const auto lowercase = [](std::string name) {
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name;
        };
        const auto resource_name = lowercase(o.module_name + "Resources");
        for (const auto &[key, binary] : binaries)
            if (lowercase(binary.name) == resource_name)
                fail("Resource module name collides with a mapped binary target: " + binary.name);
        std::set<std::string> compiled_paths;
        for (const auto &source : converted_sources) compiled_paths.insert(lowercase(source));
        for (const auto &requested : o.resources)
            if (compiled_paths.count(lowercase(requested)))
                fail("Runtime resource overlaps a compiled source: " + requested);
        for (const auto &[id, target] : converted) {
            if (target.dynamic && !binaries.empty())
                fail("Runtime resources with a mapped binary require local static libraries.");
            if (target.executable || !target.object_artifacts.empty() ||
                (target.dynamic && converted.size() != 1))
                fail("Runtime resources require local static libraries or one standalone shared library.");
            if (lowercase(target.name) == resource_name)
                fail("Resource module name collides with a converted CMake target: " + target.name);
        }
    }
    for (const auto &[id, target] : converted)
        reject_exclusion(target.headers, "public header directory");
    if (o.narrow_target_path) {
        std::vector<fs::path> narrow_public_header_roots;
        if (narrow_hidden_graph)
            for (const auto &[id, target] : converted)
                if (narrow_hidden_targets.count(id) == 0 && !target.executable)
                    narrow_public_header_roots.push_back(portable_key(target.headers));
        if (has_fetch || !binaries.empty() || package_map || needs_auxiliary ||
            resource_plan || !o.target_excludes.empty() || !o.generated_headers.empty() ||
            !o.generated_sources.empty() || !o.prebuilt_headers.empty() ||
            o.private_interfaces || o.forward_private_interfaces || o.public_interface_headers ||
            (narrow_public_graph && (generate_module || export_headers ||
                                     o.system_sqlite3 || o.system_zlib)))
            fail("--narrow-target-path requires a standalone static source library per selected target without staged auxiliary inputs.");
        if (narrow_hidden_graph && !staged_output && !o.print_manifest)
            fail("--narrow-target-path requires staged conversion or preview of PRIVATE source dependencies.");
        if (narrow_public_graph) {
            if (!staged_output && !o.print_manifest)
                fail("--narrow-target-path requires staging or preview with --export-dependency-headers.");
            if (converted.size() != public_dependency_headers.size() + public_roots.size() + private_nodes.size())
                fail(narrow_public_cxx
                    ? "--narrow-target-path requires a graph of local PUBLIC C++ source dependencies."
                    : "--narrow-target-path requires a graph of local PUBLIC C source dependencies.");
            if (narrow_public_cxx && cxx_standard != "cxx17" && cxx_standard != "cxx20")
                fail("--narrow-target-path requires explicit ISO C++17 or C++20 for PUBLIC C++ source dependencies.");
            validate_narrow_public_header_graph_for_roots(
                converted, direct_dependencies, public_source_links, original_public_headers,
                public_roots, narrow_public_cxx ? cxx_standard.substr(3) : std::string{}, root,
                [&](const std::string &id) { return read_reply(reply_file(reply, entries.at(id))); },
                portable_key, private_nodes, selected_private_leaves);
        }
        for (auto &[id, target] : converted) {
            if (target.dynamic || target.executable || !target.object_artifacts.empty() ||
                (!target.dependencies.empty() && !narrow_hidden_graph && !narrow_public_graph &&
                 (!o.multiple_products || narrow_private_links[id] != direct_dependencies.at(id) ||
                  target.dependencies.size() != narrow_private_links[id].size())))
                fail("--narrow-target-path requires static source libraries with only direct PRIVATE links between selected products: " +
                     target.name);
            const bool hidden = narrow_hidden_targets.count(id) != 0;
            std::vector<fs::path> directories;
            if (!hidden) directories.push_back(target.headers.lexically_relative(root));
            for (const auto &source : target.source_inputs) directories.push_back(source.parent_path());
            for (const auto &[setting, include] : target.include_settings) directories.push_back(include);
            if (const auto directory = common_target_directory(directories)) {
                target.directory = *directory;
                if (hidden) {
                    const auto parent = root / *directory / "SwiftPMHeaders";
                    const auto reserved = portable_key(parent);
                    if (std::any_of(narrow_public_header_roots.begin(), narrow_public_header_roots.end(),
                                    [&](const auto &headers) {
                                        return within(headers, reserved) || within(reserved, headers);
                                    }))
                        fail("--narrow-target-path requires separate public and generated PRIVATE header directories.");
                    const auto [site, inserted] = narrow_header_parents.emplace(reserved, parent);
                    if (!inserted && site->second != parent)
                        fail("Narrow PRIVATE dependency header directories collide ignoring case: " + target.name);
                    if (inserted)
                        for (const auto &entry : fs::directory_iterator(parent.parent_path()))
                            if (portable_key(entry.path().filename()) == portable_key(parent.filename()))
                                fail("Narrow PRIVATE dependency header directory already exists: " + target.name);
                    target.headers = narrow_hidden_targets.size() == 1 ? parent : parent / target.name;
                    if (!narrow_module_maps.emplace(target.headers / "module.modulemap", target.name).second)
                        fail("Duplicate narrow PRIVATE dependency module map: " + target.name);
                }
                if (narrow_public_graph) {
                    const auto parent = root / *directory / "SwiftPMHeaders";
                    if (!narrow_header_parents.emplace(portable_key(parent), parent).second)
                        fail("Narrow PUBLIC dependency header directories collide: " + target.name);
                    for (const auto &entry : fs::directory_iterator(parent.parent_path()))
                        if (portable_key(entry.path().filename()) == portable_key(parent.filename()))
                            fail("Narrow PUBLIC dependency header directory already exists: " + target.name);
                    target.headers = parent / target.name;
                    if (private_nodes.count(id))
                        narrow_module_maps.emplace(target.headers / "module.modulemap", target.name);
                    std::vector<std::string> scoped;
                    if (private_nodes.count(id)) scoped.push_back(id);
                    for (const auto &[dependency, provenance] : private_nodes)
                        if (provenance.owner_link_sites.count(id)) scoped.push_back(dependency);
                    if (!scoped.empty()) {
                        const auto private_parent = root / *directory / "SwiftPMPrivateHeaders";
                        for (const auto &entry : fs::directory_iterator(private_parent.parent_path()))
                            if (portable_key(entry.path().filename()) == portable_key(private_parent.filename()))
                                fail("Narrow PRIVATE header staging directory already exists: " + target.name);
                        if (!private_parents.insert(private_parent).second)
                            fail("Narrow PRIVATE header staging directory collides: " + target.name);
                        for (const auto &dependency : scoped) {
                            const auto relative = fs::path("SwiftPMPrivateHeaders") / converted.at(dependency).name;
                            target.settings.push_back(".headerSearchPath(" + swift(relative.generic_string()) + ")");
                            for (const auto &[path, source] : private_headers.at(dependency))
                                if (!private_copies.emplace(root / *directory / relative / path, source).second)
                                    fail("Narrow PRIVATE header staging path collides: " + path.string());
                        }
                    }
                }
                target.sources.clear();
                for (const auto &source : target.source_inputs)
                    target.sources.push_back(swift(source.lexically_relative(*directory).generic_string()));
                std::sort(target.sources.begin(), target.sources.end());
                for (auto &setting : target.settings)
                    if (const auto include = target.include_settings.find(setting); include != target.include_settings.end())
                        setting = ".headerSearchPath(" +
                                  swift(include->second.lexically_relative(*directory).generic_string()) + ")";
            } else if (narrow_public_graph) {
                fail("--narrow-target-path requires below-root directories for both PUBLIC source targets: " + target.name);
            } else if (narrow_hidden_graph) {
                fail("--narrow-target-path requires below-root directories for the selected target and its PRIVATE dependencies: " +
                     target.name);
            }
        }
    }
    if (narrow_public_graph) {
        std::vector<fs::path> directories;
        for (const auto &[id, node] : converted) {
            const auto path = portable_key(node.directory);
            if (std::any_of(directories.begin(), directories.end(), [&](const auto &other) {
                    return within(path, other) || within(other, path);
                }))
                fail("--narrow-target-path requires disjoint PUBLIC source target directories.");
            directories.push_back(path);
        }
    }
    if (!selected_private_leaves.empty()) {
        // This directory is independent of every original CMake target path.
        // Reject case-insensitive collisions before changing the manifest graph.
        reject_exclusion(private_product_directory, "private product facade directory");
        for (const auto &entry : fs::directory_iterator(root))
            if (portable_key(entry.path().filename()) == portable_key(private_product_directory.filename()))
                fail("Private product facade directory already exists.");
        std::set<fs::path> module_names;
        for (const auto &[id, target] : converted) module_names.insert(portable_key(target.name));
        for (const auto &id : selected_private_leaves) {
            auto &implementation = converted.at(id);
            const auto name = implementation.name;
            const auto internal_name = name + "_cmake2spm_impl";
            if (!module_names.insert(portable_key(internal_name)).second)
                fail("Private implementation module name collides with a converted CMake target: " + internal_name);
            if (!implementation.libraries.empty())
                fail("A separately selected PRIVATE source product cannot link additional libraries: " + name);
            const auto facade_id = id + "#cmake2spm-product";
            if (converted.count(facade_id))
                fail("Private product facade identity collides with a CMake target: " + name);
            // Link the same implementation from every private owner, but do not
            // expose its headers unless the consumer selects its facade product.
            for (auto &[owner_id, owner] : converted)
                for (auto &dependency : owner.dependencies)
                    if (dependency == swift(name)) dependency = swift(internal_name);
            implementation.name = internal_name;
            narrow_module_maps.at(implementation.headers / "module.modulemap") = internal_name;

            Target facade;
            facade.name = name;
            facade.directory = (private_product_directory / name).lexically_relative(root);
            facade.headers = root / facade.directory / "include";
            facade.sources = {swift("shim.c")};
            facade.dependencies = {swift(internal_name)};
            converted.emplace(facade_id, std::move(facade));
            staged_public_headers.emplace(facade_id, private_headers.at(id));
            public_roots.insert(facade_id);
            for (auto &product : product_ids)
                if (product == id) product = facade_id;
            private_product_facades.emplace(id, facade_id);
        }
    }
    if (staged_output && converted.size() == 1 && !primary.executable && !primary.dynamic &&
        !has_fetch && binaries.empty()) {
        for (const auto &path : localized_strings_directories(root)) {
            const auto key = portable_key(path);
            if (primary.directory != "." && !within(portable_key(primary.directory), key)) continue;
            if (within("swiftpmresources", key) ||
                std::any_of(folded_target_excludes.begin(), folded_target_excludes.end(),
                            [&](const auto &excluded) { return within(excluded, key) || within(key, excluded); }) ||
                std::any_of(exclusion_protected_paths.begin(), exclusion_protected_paths.end(),
                            [&](const auto &input) { return within(input, key) || within(key, input); }))
                continue;
            const auto name = path.generic_string();
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_./+ -]+"))) continue;
            std::cerr << "SwiftPM may scan localized strings in " << swift(name)
                      << " and require defaultLocalization. If they are not SwiftPM resources, rerun with "
                      << "--target-exclude " << swift(name) << " to keep the files without scanning them.\n";
        }
    }
    const auto output = render_manifest(root, package_name, converted, primary, c_dialect, cxx_standard,
                                        mappings, o.resources, macos_minimum, !o.configured_resources.empty(),
                                        product_ids, target_excludes, ios ? ios->minimum : std::string{});
    for (const auto &[bundle, inputs] : archives_to_pack) {
        fs::create_directories(bundle.parent_path());
        if (inferred_archive && inputs.archive == inferred_archive->archive) {
            // Copy the declared headers only, not the whole source include directory.
            const TempDirectory selected_headers;
            for (const auto &file : inferred_archive->exported_headers) {
                fs::create_directories((selected_headers.path / file).parent_path());
                fs::copy_file(inputs.headers / file, selected_headers.path / file);
            }
            fs::copy_file(inputs.headers / "module.modulemap", selected_headers.path / "module.modulemap");
            if (auto_artifact)
                pack_static_artifactbundle(bundle, o.artifact_triple, inputs.archive,
                                           fs::canonical(selected_headers.path), o.artifact_version);
            else pack_static_xcframework(bundle, inputs.archive, fs::canonical(selected_headers.path), apple_platform);
        } else pack_static_xcframework(bundle, inputs.archive, inputs.headers, AppleBinaryPlatform::macos);
    }
    if (o.print_manifest) {
        std::cout << output;
        return;
    }
    if (resource_plan) resource_plan->write_target(root);
    const auto write_public_headers = [&](const std::string &id, const Target &target,
                                          const std::map<fs::path, fs::path> &headers) {
        if (!fs::create_directory(target.headers)) fail("Cannot reserve the public header directory.");
        std::string map = "module " + target.name + " {\n";
        if (narrow_public_cxx) map += "  requires cplusplus\n";
        std::string umbrella = "#pragma once\n";
        for (const auto &[relative, source] : headers) {
            const auto destination = target.headers / relative;
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination);
            map += "  textual header " + swift(relative.generic_string()) + "\n";
            if (public_roots.count(id)) umbrella += "#include " + swift(relative.generic_string()) + "\n";
        }
        if (public_roots.count(id)) {
            create_file(target.headers / umbrella_name, umbrella);
            map += "  header " + swift(umbrella_name) + "\n  export *\n";
        }
        create_file(target.headers / "module.modulemap", map + "}\n");
    };
    if (!needs_auxiliary) {
        // Generated only in the new staging tree, whose transaction handles rollback.
        for (const auto &[key, parent] : narrow_header_parents)
            if (!fs::create_directory(parent))
                fail("Cannot reserve a narrow dependency header directory.");
        if (!private_product_facades.empty()) {
            if (!fs::create_directory(private_product_directory))
                fail("Cannot reserve the private product facade directory.");
            for (const auto &[id, facade_id] : private_product_facades) {
                const auto directory = root / converted.at(facade_id).directory;
                if (!fs::create_directory(directory))
                    fail("Cannot reserve a private product facade target directory.");
                create_file(directory / "shim.c", "typedef int cmake2spm_private_product_translation_unit;\n");
            }
        }
        if (narrow_public_graph)
            for (const auto &[id, headers] : staged_public_headers)
                write_public_headers(id, converted.at(id), headers);
        for (const auto &parent : private_parents)
            if (!fs::create_directory(parent))
                fail("Cannot reserve the scoped PRIVATE header staging directory.");
        for (const auto &[destination, source] : private_copies) {
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination);
        }
        for (const auto &[map, name] : narrow_module_maps) {
            if ((narrow_hidden_targets.size() > 1 || !private_nodes.empty()) &&
                !fs::create_directory(map.parent_path()))
                fail("Cannot reserve the narrow PRIVATE dependency module map directory.");
            create_file(map, "module " + name + " {}\n");
        }
        create_file(manifest, output);
        return;
    }
    if (!fs::create_directory(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    try {
        if (generate_module) create_file(auxiliary / "module.modulemap", modulemap);
        if (export_headers) {
            fs::create_directory(header_root);
            for (const auto &[name, path] : exports) {
                const auto destination = header_root / name;
                fs::create_directories(destination.parent_path());
                fs::copy_file(path, destination);
            }
        }
        for (const auto &[id, target] : converted) {
            if (const auto staged = staged_public_headers.find(id); staged != staged_public_headers.end()) {
                write_public_headers(id, target, staged->second);
            } else if (o.multiple_products ? !target.executable && target.headers.parent_path() == auxiliary
                                           : id != selected_id) {
                fs::create_directory(target.headers);
                create_file(target.headers / "module.modulemap", "module " + target.name + " {}\n");
            }
        }
        create_file(manifest, output);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(auxiliary, ignored);
        throw;
    }
}

void convert_staged(Options options, bool allow_existing_ios_bundle = true) {
    const auto source = fs::canonical(options.project);
    options.cmake_source = relative_cmake_source(source, options.cmake_source).generic_string();
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto staged = fs::canonical(requested.parent_path()) / requested.filename();
    if (within(source, staged) || exists_any(staged))
        fail("--stage-dir must be a new directory outside the input project.");
    if (!fs::create_directory(staged)) fail("Cannot reserve the staging directory.");
    try {
        fs::path versioned_macos_bundle;
        bool allow_versioned_macos = false;
#if defined(__APPLE__) && defined(__aarch64__)
        allow_versioned_macos = allow_existing_ios_bundle && options.auto_xcframework &&
                               !options.print_manifest && !options.target.empty() && !options.multiple_products;
#endif
        copy_checkout(source, staged, options.stage_excludes,
                      allow_versioned_macos ? &versioned_macos_bundle : nullptr);
        options.project = staged;
        convert(options, allow_existing_ios_bundle, versioned_macos_bundle);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(staged, ignored);
        throw;
    }
}

void convert_dual_ios(Options options) {
#if defined(__APPLE__) && defined(__aarch64__)
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto parent = fs::canonical(requested.parent_path());
    const auto output = parent / requested.filename();
    const auto source = fs::canonical(options.project);
    if (within(source, output) || within(source, parent) || exists_any(output))
        fail("--stage-dir must be a new directory outside the input project.");
    const TempDirectory scratch(parent);
    options.ios_device_and_simulator = false;
    options.defines.insert(options.defines.end(), {"CMAKE_SYSTEM_NAME=iOS", "CMAKE_OSX_ARCHITECTURES=arm64"});
    const auto configure = [&](const char *sdk, const char *name) {
        auto next = options;
        next.stage_dir = scratch.path / name;
        next.defines.push_back(std::string("CMAKE_OSX_SYSROOT=") + sdk);
        convert_staged(next, false);
        return next.stage_dir;
    };
    const auto device = configure("iphoneos", "device");
    const auto simulator = configure("iphonesimulator", "simulator");
    require_matching_staged_packages(device, simulator);
    const auto only_bundle = [](const fs::path &package) {
        fs::path bundle;
        for (const auto &entry : fs::directory_iterator(package / "SwiftPMBinaryArtifacts")) {
            if (!bundle.empty() || entry.path().extension() != ".xcframework" ||
                entry.symlink_status().type() != fs::file_type::directory)
                fail("Expected exactly one XCFramework within each staged iOS package.");
            bundle = entry.path();
        }
        if (bundle.empty()) fail("No staged XCFramework for iOS packaging.");
        return bundle;
    };
    const auto native = only_bundle(device), simulated = only_bundle(simulator);
    const auto combined = scratch.path / native.filename();
    combine_single_slice_ios_xcframeworks(combined, native, simulated);
    // These paths belong to this invocation's scratch tree only.
    fs::remove_all(native);
    fs::rename(combined, native);
    if (renamex_np(device.c_str(), output.c_str(), RENAME_EXCL))
        os_error("publish staged iOS package without replacing an existing destination");
#else
    (void)options;
    fail("--ios-device-and-simulator requires Apple Silicon and Xcode.");
#endif
}

} // namespace

void generate(Options options) {
    if (!options.resource_dirs.empty()) {
        const auto files = expand_resource_directories(fs::canonical(options.project), options.resource_dirs);
        options.resources.insert(options.resources.end(), files.begin(), files.end());
    }
    if (options.ios_device_and_simulator) {
        convert_dual_ios(std::move(options));
    } else if (options.print_manifest) {
        const TempDirectory scratch;
        options.stage_dir = scratch.path / "source";
        convert_staged(std::move(options));
    } else if (!options.stage_dir.empty()) {
        convert_staged(std::move(options));
    } else {
        convert(options);
    }
}

} // namespace cmake2spm
