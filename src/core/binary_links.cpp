#include "binary_links.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace cmake2spm {

TargetBinaryLinker::TargetBinaryLinker(const BinaryLinkContext &context, BinaryLinkState &state,
    TargetBinaryLinks &links, const Json &target, const std::string &id, const std::string &type,
    bool object_edge, Target &result, const Json &public_compile)
    : context(context), state(state), links(links), target(target), id(id), type(type),
      object_edge(object_edge), result(result), public_compile(public_compile) {}

bool TargetBinaryLinker::one_edge_at(const char *key, const std::string &dependency, std::size_t site) const {
    const auto edges = target.value(key, Json::array());
    return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
        return !edge.contains("fromDependency") && !edge.contains("fragment") &&
               edge.value("id", "") == dependency && edge.contains("backtrace") &&
               edge.at("backtrace").get<std::size_t>() == site;
    }) == 1;
}
bool TargetBinaryLinker::publishes_binary_headers(const std::string &dependency, std::size_t site) const {
    return one_edge_at("compileDependencies", dependency, site) &&
           one_edge_at("interfaceCompileDependencies", dependency, site) &&
           one_edge_at("interfaceLinkLibraries", dependency, site);
}

fs::path TargetBinaryLinker::add_raw(const fs::path &archive, const std::string &key_name) {
    auto &used_raw_links = links.used_raw_links;
    auto &required_archive_headers = links.required_archive_headers;
    const auto &reject_resource_archive = context.reject_resource_archive;
    const auto &binaries = context.binaries;
    const auto &root = context.root;
    const auto &binary_arch = context.binary_arch;
    const auto &ios = context.ios;
    const auto &apple_platform = context.apple_platform;
    const auto &toolchain = context.toolchain;
    const auto &macos_minimum = context.macos_minimum;
    const auto &fetched = context.fetched;
    auto &used_binaries = state.used_binaries;
    auto &names = state.names;
    auto &archives_to_pack = state.archives_to_pack;
    auto &binary_slices = state.slices;
    auto &used_payloads = state.used_payloads;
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
}

void TargetBinaryLinker::add_named(const Json &imported, const BinaryMapping &binary,
    const std::string &dependency_id, std::size_t site, bool forwarded) {
    auto &binary_links = links.binary_links;
    auto &binary_includes = links.binary_includes;
    auto &outward_binary_includes = links.outward_binary_includes;
    auto &implicit_xcframework_headers = links.implicit_xcframework_headers;
    auto &implicit_dynamic_framework = links.implicit_dynamic_framework;
    const auto &root = context.root;
    const auto &selected_id = context.selected_id;
    const auto &ios = context.ios;
    const auto &toolchain = context.toolchain;
    const auto &binary_arch = context.binary_arch;
    const auto &apple_platform = context.apple_platform;
    const auto &macos_minimum = context.macos_minimum;
    const bool mapped_ios = context.mapped_ios;
    const bool reused_ios_bundle = context.reused_ios_bundle;
    const bool uses_dynamic_macos_bundle = context.uses_dynamic_macos_bundle;
    const auto &o = context.options;
    const auto &reject_resource_archive = context.reject_resource_archive;
    auto &binary_slices = state.slices;
    auto &used_binaries = state.used_binaries;
    auto &names = state.names;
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
}

} // namespace cmake2spm
