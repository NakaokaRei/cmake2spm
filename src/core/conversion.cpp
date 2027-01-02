#include "compiler_metadata.hpp"
#include "configured_headers.hpp"
#include "configured_input_plan.hpp"
#include "installed_header_graph.hpp"
#include "conversion.hpp"
#include "conversion_internal.hpp"
#include "target_selection.hpp"
#include "target_exclusions.hpp"
#include "localized_exclusions.hpp"
#include "target_compilation.hpp"
#include "target_graph.hpp"
#include "narrow_layout.hpp"
#include "native_zlib.hpp"
#include "installed_threads_probe.hpp"
#include "header_output.hpp"
#include "header_dependency_closure.hpp"
#include "header_utility.hpp"
#include "artifactbundle.hpp"
#include "binary_links.hpp"
#include "cmake.hpp"
#include "compile_settings.hpp"
#include "fetchcontent.hpp"
#include "fetch_resolution.hpp"
#include "files.hpp"
#include "public_headers.hpp"
#include "inferred_archive.hpp"
#include "manifest.hpp"
#include "resources.hpp"
#include "resource_compatibility.hpp"
#include "target_path.hpp"
#include "xcframework.hpp"
#include "xcframework_discovery.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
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

void detail::convert(const Options &input, bool allow_existing_ios_bundle,
                     const fs::path &staged_macos_bundle, const fs::path &original_source) {
    auto o = input;
    validate_public_header_preludes(o.public_header_preludes);
    const auto root = fs::weakly_canonical(o.project);
    const bool staged_output = !o.print_manifest && !o.stage_dir.empty();
    if ((!o.build_headers.empty() || !o.build_header_utilities.empty()) && (original_source.empty() || within(original_source, root) ||
        (!staged_output && !o.print_manifest)))
        fail("--build-header requires a disposable conversion source tree.");
    if (o.auto_configured_headers && (original_source.empty() || within(original_source, root) ||
        (!staged_output && !o.print_manifest)))
        fail("--auto-configured-headers requires a disposable conversion source tree.");
    const bool automatic_localization = input.auto_headers && input.target_excludes.empty() &&
        (staged_output || o.print_manifest);
    TargetExclusions exclusions(root, o.target_excludes, staged_output, automatic_localization);
    const auto portable_key = portable_target_path;
    const auto reject_exclusion = [&](const fs::path &path, const char *kind) {
        exclusions.protect(path, kind);
    };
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
    bool export_headers = !o.exported_headers.empty();
    const auto auxiliary = root / "SwiftPMHeaders";
    auto header_root = fs::weakly_canonical(export_headers ? auxiliary / o.module_name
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

    const bool infer_configured_utility_headers = o.auto_xcframework && o.export_dependency_headers &&
        !o.multiple_products && cmake_root == root && o.generated_headers.empty() &&
        o.generated_sources.empty() && o.build_headers.empty() && o.build_header_utilities.empty();
    auto prebuilt_headers = plan_prebuilt_headers(root, o.prebuilt_headers, o.generated_headers,
                                                  infer_configured_utility_headers);
    const auto &supplied_headers = prebuilt_headers.supplied;
    std::set<std::string> used_header_utilities;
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
    const ResourceCompatibility resource_compatibility(static_cast<bool>(resource_plan), root, o.resources, mappings);
    const auto reject_resource_archive = [&](const fs::path &archive) {
        resource_compatibility.reject_archive(archive);
    };
    if ((o.forward_private_interfaces || o.export_dependency_headers) && package_map)
        fail("Header export and INTERFACE forwarding support binaryTarget mappings, not Swift package products.");
    if (o.private_interfaces && package_map)
        fail("--private-interfaces supports binaryTarget mappings, not mappings to Swift packages.");
    if ((!o.fetchcontent_sources.empty() || o.auto_fetchcontent) && package_map)
        fail("FetchContent staging only supports binaryTarget package mappings.");
    const TempDirectory build;
    auto build_root = fs::canonical(build.path);
    auto defines = o.defines;
    std::vector<fs::path> explicit_archives;
    for (const auto &[key, mapping] : binaries)
        if (key.rfind("file:", 0) == 0)
            explicit_archives.push_back(root / fs::path(key.substr(5)));
    FetchSubdirs acquired_subdirs;
    const auto fetch_specs = o.auto_fetchcontent ? acquire_fetchcontent(root, cmake_root, defines, explicit_archives, acquired_subdirs)
        : o.fetchcontent_sources;
    auto fetched = prepare_fetchcontent(fetch_specs, root, build_root, defines, explicit_archives, acquired_subdirs);
    std::set<fs::path> used_payloads;
    const auto validate_fetched_exclusions = [&] {
        for (const auto &snapshot : fetched) {
            reject_exclusion(snapshot.source, "FetchContent source tree");
            resource_compatibility.reject_fetched_tree(snapshot.source);
        }
    };

    validate_fetched_exclusions();
    bool has_fetch = !fetched.empty();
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
    // Always evaluate the ordinary configure before adding any automatic
    // inspection hook. A project may branch on CMAKE_PROJECT_TOP_LEVEL_INCLUDES.
    const bool eligible_native_zlib_probe = (staged_output || o.print_manifest) && o.multiple_products &&
        !o.executable && !o.system_zlib && !o.system_sqlite3 &&
        !o.auto_xcframework && o.artifact_triple.empty() && !package_map && binaries.empty() &&
        !has_fetch && !resource_plan && !o.private_interfaces && !o.public_interface_headers &&
        !o.forward_private_interfaces && !o.narrow_target_path && !o.export_dependency_headers &&
        o.generated_headers.empty() && o.generated_sources.empty() && o.prebuilt_headers.empty() &&
        !o.auto_configured_headers && o.build_headers.empty() && o.build_header_utilities.empty() &&
        o.extra_libraries.empty() && o.omit.empty() && !o.omit_standard_flags;
    const auto eligible_default_configured_headers = [&] {
        return (staged_output || o.print_manifest) && o.auto_headers && !o.executable && !has_fetch &&
            !o.auto_fetchcontent && o.fetchcontent_sources.empty() && !o.auto_xcframework && o.artifact_triple.empty() &&
            !package_map && binaries.empty() && !resource_plan && !o.system_zlib && !o.system_sqlite3 &&
            !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces &&
            !o.export_dependency_headers && !o.narrow_target_path && o.target_excludes.empty() &&
            o.generated_headers.empty() && o.generated_sources.empty() && o.prebuilt_headers.empty() &&
            o.build_headers.empty() && o.build_header_utilities.empty() && o.fetch_generated_headers.empty() &&
            o.headers.empty() && o.header.empty() && o.exported_headers.empty();
    };
    const bool trace_default_headers = eligible_default_configured_headers() &&
        !original_source.empty() && !within(original_source, root) && cmake_root == root &&
        may_trace_root_configured_headers(cmake_root);
    // A root-only configure trace proves configure_file inputs; full import
    // traces are separately required for automatic archive packaging.
    const bool trace_configured_headers = o.auto_configured_headers || trace_default_headers;
    const auto archive_trace = (o.auto_xcframework || !o.artifact_triple.empty())
        ? build_root / "cmake2spm-unknown-archives.jsonl" : fs::path{};
    const auto configure_trace = !archive_trace.empty() ? archive_trace : trace_configured_headers
        ? build_root / "cmake2spm-configure-trace.jsonl" : fs::path{};
    const auto trace_source = archive_trace.empty() && trace_configured_headers
        ? cmake_root / "CMakeLists.txt" : fs::path{};
    configure(cmake_root, build_root, defines, o.print_manifest, configure_trace, trace_source);
    std::unique_ptr<TempDirectory> replay_build;
    if (!has_fetch && !o.auto_configured_headers && o.build_headers.empty() && o.build_header_utilities.empty() && can_infer_normal_fetchcontent(o, original_source) &&
        fs::is_directory(build_root / "_deps")) {
        replay_build = std::make_unique<TempDirectory>();
        const auto replay_root = fs::canonical(replay_build->path);
        fetched = infer_normal_fetchcontent(o, original_source, root, build_root, replay_root);
        if (!fetched.empty()) {
            build_root = replay_root;
            has_fetch = true;
            validate_fetched_exclusions();
        }
    }

    // A verified native, ordinary static archive graph can take the same
    // conversion path as an explicit --auto-xcframework invocation.
    if (staged_output && !original_source.empty() && !has_fetch &&
        can_infer_native_apple_archives(o, root, build_root))
        o.auto_xcframework = true;

    std::unique_ptr<TempDirectory> zlib_build;
    if (eligible_native_zlib_probe && !o.auto_xcframework && !has_fetch && !fs::is_directory(build_root / "_deps") &&
        configured_native_zlib_candidate(build_root, o.configuration)) {
        zlib_build = std::make_unique<TempDirectory>();
        const auto probe_root = fs::canonical(zlib_build->path);
        auto probe_defines = defines;
        if (add_native_zlib_probe(probe_root, probe_defines)) {
            const TempDirectory trace_build;
            const auto trace_root = fs::canonical(trace_build.path);
            const auto normal_trace = trace_root / "native-zlib-trace.jsonl";
            const auto probe_trace = probe_root / "native-zlib-trace.jsonl";
            configure(cmake_root, trace_root, defines, o.print_manifest, normal_trace);
            require_matching_native_zlib_graphs(build_root, trace_root, o.configuration);
            configure(cmake_root, probe_root, probe_defines, o.print_manifest, probe_trace);
            require_matching_native_zlib_graphs(build_root, probe_root, o.configuration);
            require_matching_native_zlib_imports(normal_trace, probe_trace, probe_root, o.configuration);
            build_root = probe_root;
            o.probe_native_zlib = true;
        }
    }
    if (o.treat_fetched_system_includes_as_normal && (!has_fetch || !o.multiple_products))
        fail("--treat-fetched-system-includes-as-normal requires resolved fetched static source targets.");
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
    // Reuse only an existing local static iOS bundle in an explicitly selected
    // source graph, including proven PRIVATE INTERFACE forwarding.
    // Synthesizing or combining slices remains a separate mode. Utility-owned headers need
    // their own explicit mapping and exact configure-trace proof.
    const bool ios_configured_header_graph = ios && allow_existing_ios_bundle &&
        o.auto_xcframework && o.export_dependency_headers && !o.multiple_products &&
        cmake_root == root && o.prebuilt_headers.empty() &&
        o.generated_sources.empty() && o.build_headers.empty() && o.build_header_utilities.empty();
    const bool ios_declared_utility_graph = ios && allow_existing_ios_bundle &&
        infer_configured_utility_headers &&
        !prebuilt_headers.inferred_configured_headers.empty() &&
        prebuilt_headers.inferred_configured_headers.size() == o.prebuilt_headers.size();
    const auto requested_ios_headers = ios ? o.generated_headers : Strings{};
    if (o.auto_xcframework && ios && !o.generated_headers.empty() && !ios_configured_header_graph)
        fail("iOS configure-generated headers require a selected local static XCFramework source graph with --export-dependency-headers.");
    if (ios && !o.prebuilt_headers.empty() && (o.export_dependency_headers || o.forward_private_interfaces) &&
        !ios_declared_utility_graph)
        fail("iOS XCFramework source graphs require explicitly mapped, inferred private configure-generated utility headers.");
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
    std::map<fs::path, ArchivePackInput> archives_to_pack;
    const auto built_header_utilities = materialize_header_utilities(o, root, cmake_root, build_root);
    if (!o.build_header_utilities.empty()) {
        o.generated_headers = built_header_utilities.inferred_headers;
        o.prebuilt_headers = built_header_utilities.inferred_prebuilt;
        prebuilt_headers = plan_prebuilt_headers(root, o.prebuilt_headers, o.generated_headers);
    }
    const bool eligible_apple_graph_headers = ios_configured_header_graph ||
        (!ios && o.auto_xcframework && o.export_dependency_headers &&
         !o.multiple_products && cmake_root == root && binary_arch == "arm64" && !macos_minimum.empty() &&
         o.generated_headers.empty() && o.generated_sources.empty() && o.prebuilt_headers.empty() &&
         o.build_headers.empty() && o.build_header_utilities.empty());
    auto configured_inputs = plan_configured_inputs(o, root, cmake_root, build_root, auxiliary,
        eligible_default_configured_headers(), trace_default_headers && !o.probe_native_zlib,
        eligible_apple_graph_headers);
    if (!prebuilt_headers.inferred_configured_headers.empty()) {
        if (!ios_declared_utility_graph && (ios || binary_arch != "arm64" || macos_minimum.empty()))
            fail("Inferred prebuilt configured headers require a static arm64 macOS or iOS XCFramework source graph.");
        const auto reply = build_root / ".cmake/api/v1/reply";
        const auto configuration = read_configuration(reply, o.configuration, nullptr, "--auto-xcframework");
        auto plan = infer_declared_configured_utility_headers(o, configuration, reply, root,
                                                             cmake_root, build_root, prebuilt_headers);
        o.generated_headers = std::move(plan.generated);
        configured_inputs.by_target = std::move(plan.by_target);
    }
    const auto &configured_header_proofs = configured_inputs.by_target;
    if (ios_configured_header_graph && !requested_ios_headers.empty()) {
        auto requested = requested_ios_headers;
        auto proven = o.generated_headers;
        std::sort(requested.begin(), requested.end());
        std::sort(proven.begin(), proven.end());
        if (configured_header_proofs.empty() || requested != proven)
            fail("Explicit iOS generated headers must match the proven private configure-generated headers.");
    }
    const bool inferred_public_configured_graph = configured_inputs.public_graph;
    const auto &inferred_configured_package_name = configured_inputs.package_name;
    if (!configured_inputs.export_directory.empty()) {
        export_headers = true;
        header_root = configured_inputs.export_directory;
    }
    const auto staged_headers = stage_generated_headers(root, build_root, o.generated_headers);
    const auto &approved_headers = staged_headers.build_inputs;
    // Existing binary bundles must be copied unchanged. A configure output
    // may not replace their headers, even through an explicitly staged alias.
    if (o.auto_xcframework)
        for (const auto &destination : staged_headers.destinations)
            for (const auto &part : portable_key(destination.lexically_relative(root)))
                if (part.extension() == ".xcframework")
                    fail("Generated header overlaps an existing XCFramework: " +
                         destination.lexically_relative(root).generic_string());
    verify_configured_prebuilt_headers(root, prebuilt_headers, staged_headers);
    const auto staged_sources = stage_generated_sources(root, build_root, o.generated_sources);
    std::set<fs::path> used_generated_sources;
    const auto exports = select_exports(root, o.exported_headers);
    const auto reply = build_root / ".cmake/api/v1/reply";
    std::string generator;
    const auto configuration = read_configuration(reply, o.configuration, (o.executable || o.multiple_products) ? &generator : nullptr,
                                                  auto_artifact ? "--auto-artifactbundle" : o.auto_xcframework ? "--auto-xcframework" : (package_map || !binaries.empty()) ? "--package-map" : o.auto_headers ? "--auto-headers" :
                                                  o.public_interface_headers ? "--public-interface-headers" :
                                                  o.export_dependency_headers ? "--export-dependency-headers" :
                                                  o.forward_private_interfaces ? "--forward-private-interfaces" : nullptr);
    if (o.preserve_native_link_libraries)
        o.native_implicit_cxx_math = read_native_implicit_cxx_math(build_root);
    const auto selection = select_targets(o, configuration, reply, cmake_root, build_root);
    const auto &entries = selection.entries;
    const auto &selected_id = selection.selected_id;
    const auto &available_products = selection.available_products;
    const auto &selected_products = selection.selected_products;
    const bool inferred_module_product = o.auto_module_header && o.multiple_products && o.product_targets.empty();
    if (inferred_module_product &&
        (selected_products.size() != 1 ||
         read_reply(reply_file(reply, entries.at(selected_id))).at("type") != "STATIC_LIBRARY"))
        fail("--auto-module-header without a target requires exactly one project-owned static library; specify its target name.");
    const auto &package_name = inferred_configured_package_name.empty() ? selection.package_name : inferred_configured_package_name;
    const auto &abstract_entries = selection.abstract_entries;
    const auto read_local_target = [&](const std::string &id) -> std::optional<Json> {
        const auto entry = entries.find(id);
        if (entry == entries.end()) return std::nullopt;
        const auto target = read_reply(reply_file(reply, entry->second));
        if ((staged_output || o.print_manifest) && cmake_root == root &&
            !has_fetch && !package_map && binaries.empty() && !o.auto_xcframework && !auto_artifact &&
            !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces &&
            o.extra_libraries.empty())
            return native_threads_source_layout_view(configuration,target,reply,root,build_root);
        return target;
    };
    // Infer the narrow layout only for a staged or preview graph proven by a
    // read-only preflight; the normal conversion validation still applies.
    TargetHeaderFiles installed_header_groups;
    if (cmake_root == root && eligible_default_configured_headers() &&
        !exists_any(auxiliary) && auxiliary == fs::weakly_canonical(auxiliary)) {
        const auto roots = o.multiple_products ? selected_products : std::set<std::string>{selected_id};
        if (const auto installed = infer_installed_header_graph(configuration, selection, roots, reply, root))
            installed_header_groups = *installed;
    }
    bool inferred_private_only = false;
    if (installed_header_groups.empty() && (o.multiple_products || inferred_public_configured_graph) && !o.narrow_target_path && !o.export_dependency_headers &&
        (staged_output || o.print_manifest) && cmake_root == root &&
        !o.auto_xcframework && !auto_artifact && !package_map && binaries.empty() && !has_fetch &&
        !resource_plan && !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces &&
        !o.system_zlib && !o.system_sqlite3 && o.target_excludes.empty() &&
        o.generated_sources.empty() && (o.generated_headers.empty() || inferred_public_configured_graph) && o.prebuilt_headers.empty() &&
        o.omit.empty() && !o.omit_standard_flags && o.compile_definition_edits.empty() &&
        o.extra_libraries.empty() && o.headers.empty() && o.header.empty() && o.exported_headers.empty()) {
        const auto roots = o.multiple_products ? selected_products : std::set<std::string>{selected_id};
        const auto layout = infer_scoped_source_layout(roots, root, build_root, read_local_target, portable_key,
            inferred_public_configured_graph ? configured_header_proofs : std::map<std::string, std::set<fs::path>>{});
        if (layout != ScopedSourceLayout::none) {
            o.narrow_target_path = true;
            o.export_dependency_headers = true;
            inferred_private_only = layout == ScopedSourceLayout::private_dependencies;
        }
    }
    if (inferred_public_configured_graph && (!o.narrow_target_path || !o.export_dependency_headers || inferred_private_only))
        fail("Configured headers in PUBLIC source dependencies require a proven scoped source layout.");
    // The user already requested a target-scoped layout. Automatically select
    // PUBLIC header staging when the evaluated source graph proves a PUBLIC
    // link. Do not retry with a less strict layout if its validation fails.
    if (o.multiple_products && o.narrow_target_path && !o.export_dependency_headers &&
        !o.auto_xcframework && !auto_artifact && !package_map && binaries.empty() && !has_fetch &&
        !resource_plan && !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces &&
        !o.system_zlib && !o.system_sqlite3 && o.target_excludes.empty() &&
        o.generated_sources.empty() && o.generated_headers.empty() && o.prebuilt_headers.empty() &&
        has_proven_public_link_in_static_source_graph(selected_products, read_local_target))
        o.export_dependency_headers = true;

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

    // Only combine existing bundles with fully proven raw archives for an
    // ordinary, explicitly selected single static source library. Other
    // destination/layout/usage shapes keep their original rejection path.
    InferredArchives mixed_raw_archives;
    const bool eligible_mixed = allow_existing_ios_bundle && o.auto_xcframework &&
        (staged_output || o.print_manifest) && !uses_dynamic_macos_bundle &&
        !o.multiple_products && !o.executable && cmake_root == root &&
        binary_arch == "arm64" && (ios || !macos_minimum.empty()) &&
        !package_map && binaries.empty() && !has_fetch && !resource_plan &&
        !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces &&
        !o.export_dependency_headers && !o.narrow_target_path && o.prebuilt_headers.empty() &&
        o.generated_headers.empty() && o.generated_sources.empty() &&
        o.build_headers.empty() && o.build_header_utilities.empty();
    if (eligible_mixed)
        mixed_raw_archives = infer_mixed_private_archives(root, build_root, reply,
            read_reply(reply_file(reply, entries.at(selected_id))), abstract_entries,
            configuration.at("name").get<std::string>(), o.module_name, selected_id);
    const bool mixed_direct_apple = !mixed_raw_archives.empty();
    bool reused_ios_bundle = false, reused_macos_public_bundle = false;
    const bool discover_macos_public_bundles = !ios && !uses_dynamic_macos_bundle &&
        o.export_dependency_headers && !o.multiple_products &&
        cmake_root == root && binary_arch == "arm64" && !macos_minimum.empty();
    if (allow_existing_ios_bundle && (ios || discover_macos_public_bundles || mixed_direct_apple) && o.auto_xcframework) {
        std::map<fs::path, std::string> import_by_bundle, import_by_module;
        std::set<std::string> ordinary_imports, forwarded_imports;
        Strings owners{selected_id};
        if (o.multiple_products) owners.assign(selected_products.begin(), selected_products.end());
        auto bind_import = [&](auto &identities, const fs::path &key, const std::string &name) {
            const auto [found, inserted] = identities.emplace(portable_key(key), name);
            if (!inserted && found->second != name)
                fail(std::string("Conflicting automatic ") + (ios ? "iOS" : "macOS") +
                     " XCFramework imports for " + key.generic_string());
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
            auto discovered = infer_existing_apple_bundles(root, owner, reply, abstract_entries,
                ios.has_value() && o.forward_private_interfaces,
                id == selected_id && !o.multiple_products && !o.export_dependency_headers &&
                !resource_plan && o.prebuilt_headers.empty(), ios ? std::string{} : macos_minimum,
                mixed_direct_apple && id == selected_id);
            for (const auto &[name, binary] : discovered) {
                if (forwarded_imports.count(name))
                    fail("Conflicting automatic iOS XCFramework imports across direct and forwarded links: " + name);
                ordinary_imports.insert(name);
            }
            if (ios && o.forward_private_interfaces && !o.multiple_products && id == selected_id &&
                cmake_root == root && (o.prebuilt_headers.empty() || ios_declared_utility_graph) &&
                (o.generated_headers.empty() || ((ios_configured_header_graph || ios_declared_utility_graph) &&
                                                 !configured_header_proofs.empty()))) {
                auto flattened = infer_existing_ios_forwarded_bundles(root, owner, reply, abstract_entries,
                                                                            apple_platform, ios->minimum);
                for (const auto &[name, binary] : flattened) {
                    if (ordinary_imports.count(name))
                        fail("Conflicting automatic iOS XCFramework imports across direct and forwarded links: " + name);
                    forwarded_imports.insert(name);
                }
                discovered.insert(discovered.end(), flattened.begin(), flattened.end());
            }
            for (const auto &[name, binary] : discovered) {
                reject_exclusion(root / binary.path, "inferred existing XCFramework");
                resource_compatibility.reject_bundle(binary.path);
                bind_import(import_by_bundle, binary.path, name);
                bind_import(import_by_module, fs::path(binary.name), name);
                // The named mapping checks each selected archive, module map and include path.
                const auto [found, inserted] = binaries.emplace(name, binary);
                if (!inserted && found->second.path != binary.path)
                    fail(std::string("CMake import refers to more than one ") + (ios ? "iOS" : "macOS") + " XCFramework: " + name);
                if (ios) reused_ios_bundle = true;
                else reused_macos_public_bundle = true;
            }
        }
    }
    bool reused_macos_forwarded_bundles = false;
    if (allow_existing_ios_bundle && !ios && o.auto_xcframework && o.forward_private_interfaces &&
        !uses_dynamic_macos_bundle) {
        if (o.multiple_products || cmake_root != root || binary_arch != "arm64" || macos_minimum.empty())
            fail("Automatic macOS INTERFACE forwarding requires a single selected static library, arm64 and an explicit macOS minimum.");
        const auto owner = read_reply(reply_file(reply, entries.at(selected_id)));
        if (owner.value("type", "") != "STATIC_LIBRARY")
            fail("Automatic macOS INTERFACE forwarding requires a static source library.");
        std::set<fs::path> paths, modules;
        // A PUBLIC source chain and a PRIVATE wrapper can contribute separate
        // binary imports. Reject collisions across both discovery routes.
        for (const auto &[name, binary] : binaries) {
            paths.insert(portable_key(binary.path));
            modules.insert(portable_key(fs::path(binary.name)));
        }
        for (const auto &[name, binary] : infer_existing_macos_forwarded_bundles(
                 root, owner, reply, abstract_entries, macos_minimum)) {
            reject_exclusion(root / binary.path, "inferred existing macOS XCFramework");
            resource_compatibility.reject_bundle(binary.path);
            if (!paths.insert(portable_key(binary.path)).second ||
                !modules.insert(portable_key(fs::path(binary.name))).second ||
                !binaries.emplace(name, binary).second)
                fail("Conflicting automatic macOS XCFramework imports: " + name);
            reused_macos_forwarded_bundles = true;
        }
    }
    if (o.auto_xcframework && o.export_dependency_headers && !reused_ios_bundle && !reused_macos_public_bundle)
        fail(std::string("--auto-xcframework with --export-dependency-headers requires an existing local ") +
             (ios ? "iOS" : "macOS") + " XCFramework.");
    if (o.auto_xcframework && o.forward_private_interfaces && !reused_ios_bundle && !reused_macos_forwarded_bundles)
        fail("--auto-xcframework with --forward-private-interfaces requires an existing local iOS or macOS XCFramework.");
    if (o.auto_xcframework && resource_plan && !reused_ios_bundle &&
        !reused_macos_public_bundle && !reused_macos_forwarded_bundles)
        fail(std::string("--auto-xcframework with runtime resources requires an existing local ") +
             (ios ? "iOS" : "macOS") + " XCFramework.");
    if (o.auto_xcframework && !o.prebuilt_headers.empty() && !reused_ios_bundle &&
        !reused_macos_public_bundle && !reused_macos_forwarded_bundles)
        fail(std::string("--auto-xcframework with --prebuilt-header requires an existing local ") +
             (ios ? "iOS" : "macOS") + " XCFramework.");
    const bool uses_dynamic_ios_bundle = std::any_of(binaries.begin(), binaries.end(),
        [](const auto &entry) { return entry.second.ios_dynamic_framework; });
    const bool proven_ios_configured_headers = (ios_configured_header_graph || ios_declared_utility_graph) && reused_ios_bundle &&
        !uses_dynamic_ios_bundle && !configured_header_proofs.empty();
    if (o.auto_xcframework && !o.generated_headers.empty() &&
        !reused_macos_public_bundle && !reused_macos_forwarded_bundles && !proven_ios_configured_headers)
        fail("--auto-xcframework with generated headers requires an existing local static XCFramework graph.");
    if (uses_dynamic_ios_bundle && binaries.size() != 1)
        fail("Automatic dynamic iOS XCFramework reuse requires exactly one private framework dependency.");
    const bool mapped_ios = ios.has_value() && !binaries.empty() && (!o.auto_xcframework || reused_ios_bundle);
    if (mapped_ios) {
        if ((!reused_ios_bundle && binaries.size() != 1) || package_map || has_fetch ||
            o.private_interfaces || o.public_interface_headers ||
            ((!o.prebuilt_headers.empty() || resource_plan) && !reused_ios_bundle) ||
            (!o.generated_headers.empty() && !proven_ios_configured_headers) ||
            !o.generated_sources.empty() || o.executable || (o.multiple_products && !reused_ios_bundle))
            fail("iOS binaryTarget mappings require one direct local imported archive in an ordinary static source graph.");
        for (const auto &[key, binary] : binaries)
            if (key.rfind("file:", 0) == 0 || !binary.url.empty() || !binary.archive_headers.empty())
                fail("iOS binaryTarget mappings require a named CMake import and an existing local XCFramework.");
    }
    InferredArchives inferred_archives = std::move(mixed_raw_archives);
    if (mixed_direct_apple) {
        std::map<std::string, fs::path> existing_headers;
        if (binaries.empty() || uses_dynamic_ios_bundle)
            fail("Mixed static binary conversion requires a proven existing static XCFramework.");
        for (const auto &[name, binary] : binaries) {
            const auto slice = read_apple_binary_slice(root / binary.path, apple_platform, "arm64");
            if (!existing_headers.emplace(binary.name, slice.headers).second)
                fail("Duplicate mixed static binary module: " + binary.name);
        }
        validate_mixed_archive_headers(inferred_archives, existing_headers, o.module_name);
    }
    if ((o.auto_xcframework && !reused_ios_bundle && !uses_dynamic_macos_bundle && !reused_macos_forwarded_bundles && !reused_macos_public_bundle) || auto_artifact) {
        const std::string opt = auto_artifact ? "--auto-artifactbundle" : "--auto-xcframework";
        if (cmake_root != root) fail(opt + " requires a top-level CMake project.");
        if (auto_artifact) require_native_linux_destination(build_root, o.artifact_triple);
        else if (binary_arch != "arm64") fail(opt + " requires a standard arm64 Apple destination.");
        const bool independent_binary_products = o.multiple_products;
        if (independent_binary_products && (o.narrow_target_path || o.export_dependency_headers ||
                                            o.ios_device_and_simulator))
            fail("Multiple inferred archive products require the ordinary source layout and one configured destination.");
        const auto owners = independent_binary_products ? selected_products : std::set<std::string>{selected_id};
        std::set<std::string> modules;
        std::set<fs::path> public_headers;
        for (const auto &owner_id : owners) {
            const auto owner = read_reply(reply_file(reply, entries.at(owner_id)));
            auto module = independent_binary_products ? owner.at("name").get<std::string>() : o.module_name;
            if (independent_binary_products) {
                std::replace(module.begin(), module.end(), '-', '_');
                if (owner.value("type", "") != "STATIC_LIBRARY" || populated(owner, "archive") ||
                    populated(owner, "objectDependencies") || populated(owner, "dependencies") ||
                    populated(owner, "orderDependencies"))
                    fail("Multiple inferred binary products require independent ordinary static source libraries.");
                if (!modules.insert(module).second)
                    fail("Duplicate inferred binary source product module: " + module);
                const auto headers = read_public_include(owner, root, build_root);
                for (const auto &other : public_headers)
                    if (within(headers, other) || within(other, headers))
                        fail("Multiple inferred binary products require distinct non-overlapping public header directories.");
                public_headers.insert(headers);
            }
            const auto selected_links = owner.value("linkLibraries", Json::array());
            std::vector<Json> imports;
            for (const auto &edge : selected_links) {
                const auto found = abstract_entries.find(edge.value("id", ""));
                if (found == abstract_entries.end()) {
                    if (independent_binary_products)
                        fail("Multiple inferred binary products require only direct private imported archive links.");
                    continue;
                }
                auto candidate = read_reply(reply_file(reply, found->second));
                if (candidate.value("imported", false) && candidate.value("type", "") == "UNKNOWN_LIBRARY")
                    candidate = resolve_unknown_archive(candidate, build_root, configuration.at("name").get<std::string>());
                if (!candidate.value("imported", false) || candidate.value("type", "") != "STATIC_LIBRARY") {
                    if (independent_binary_products)
                        fail("Multiple inferred binary products require only direct private imported archive links.");
                    continue;
                }
                imports.push_back(std::move(candidate));
            }
            merge_inferred_archive_owner(inferred_archives, infer_private_archives(root, owner, imports, module, !auto_artifact), owner_id);
        }
        if (inferred_archives.empty())
            fail(opt + " found no directly linked imported static archive with declared public headers.");
        if (independent_binary_products) {
            validate_inferred_archive_set(inferred_archives, modules);
            for (const auto &[id, archive] : inferred_archives)
                for (const auto &headers : public_headers)
                    if (within(headers, archive.headers_root) || within(archive.headers_root, headers))
                        fail("An inferred archive header root overlaps a source product's public headers.");
        }
    }
    if (!inferred_archives.empty()) {
        const std::string opt = auto_artifact ? "--auto-artifactbundle" : "--auto-xcframework";
        if (exists_any(root / "SwiftPMBinaryArtifacts"))
            fail(opt + " will not overwrite SwiftPMBinaryArtifacts.");
        for (const auto &[id, archive] : inferred_archives) {
            reject_exclusion(archive.archive, "inferred static archive");
            reject_exclusion(archive.headers_root, "inferred archive header directory");
            const auto destination = fs::path("SwiftPMBinaryArtifacts") /
                (archive.module + (auto_artifact ? ".artifactbundle" : ".xcframework"));
            const auto inferred_key = "file:" + archive.archive.lexically_relative(root).generic_string();
            BinaryMapping binary;
            binary.name = archive.module;
            binary.path = destination;
            binary.linux_artifact = auto_artifact;
            binary.archive_headers = archive.headers_root.lexically_relative(root);
            if (!binaries.emplace(inferred_key, std::move(binary)).second)
                fail(opt + " found ambiguous inferred archive inputs.");
        }
    }
    const auto interface_proof = [&](const std::string &name, const std::string &directory) {
        const auto config = configuration.at("name").get<std::string>();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+")) ||
            (!config.empty() && !std::regex_match(config, std::regex("[A-Za-z0-9_.+-]+"))))
            return false;
        const auto proof = build_root / directory / config / (name + ".txt");
        return within(build_root, proof) && proof == fs::weakly_canonical(proof) &&
               fs::is_regular_file(proof) && fs::file_size(proof) == 0;
    };
    const auto has_interface_proof = [&](const std::string &name) {
        return interface_proof(name, "cmake2spm-interface");
    };
    const auto has_utility_interface_proof = [&](const std::string &name) {
        return interface_proof(name, "cmake2spm-interface-utility");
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
    std::map<fs::path, std::set<std::string>> fetched_ids;
    std::map<std::string, std::set<std::string>> fetch_link_graph;
    std::map<std::string, Target> converted;
    // Only headers already verified in a target's evaluated compile command
    // can be carried to its PUBLIC consumers.
    std::map<std::string, std::map<fs::path, bool>> public_binary_headers;
    std::map<std::string, std::set<fs::path>> public_implicit_xcframework_headers;
    std::map<std::string, std::set<fs::path>> verified_implicit_xcframework_headers;
    std::string cxx_standard;
    std::set<std::string> c_dialects;
    std::set<std::string> names, converted_sources;
    std::map<std::string, std::set<std::string>> direct_dependencies, narrow_private_links;
    SourceHeaderLinkSites narrow_private_sites;
    std::set<fs::path> product_header_roots;
    std::set<std::string> edited_definitions;
    const BinaryLinkContext binary_context{
        o, root, selected_id, binaries, fetched, ios, toolchain, binary_arch,
        apple_platform, macos_minimum, mapped_ios, reused_ios_bundle, uses_dynamic_macos_bundle,
        reject_resource_archive
    };
    BinaryLinkState binary_state{binary_slices, archives_to_pack, used_binaries, names, used_payloads};
    const CompilationContext compilation_context{
        o, root, cmake_root, build_root, reply, selected_id, ios, toolchain, fetched, entries, binaries,
        staged_sources, exports, approved_headers, public_interface_nodes, fetched_ids,
        fetch_generated_include, executable_header_root, executable_header_owner, executable_header_link_site,
        inferred_archives, export_headers, has_fetch, fetch_header_executable, reused_ios_bundle, reject_exclusion
    };
    CompilationState compilation_state{
        cxx_standard, c_dialects, converted_sources, edited_definitions, used_generated_sources,
        fetch_generated_used_by_owner, executable_header_used, public_binary_headers,
        public_implicit_xcframework_headers, verified_implicit_xcframework_headers
    };
    const TargetGraphContext graph_context{
        selection, binary_context, compilation_context, auxiliary, header_root, package_map,
        configuration, generator, raw_binary_paths, supplied_headers, built_header_utilities, configured_header_proofs,
        installed_header_groups, has_interface_proof, has_utility_interface_proof, prove_header_only_interface
    };
    TargetGraphState graph_state{
        converted, fetched_ids, fetch_generated_include, product_header_roots, used_header_utilities,
        public_interface_nodes, processed_forwarder, executable_header_link_site, executable_header_root,
        executable_header_owner, mapped_package_id, system_sqlite3_id, system_zlib_id,
        narrow_private_links, fetch_link_graph, direct_dependencies, narrow_private_sites
    };
    TargetGraphAnalyzer analyzer(graph_context, graph_state, binary_state, compilation_state);

    Strings product_ids;
    if (o.multiple_products) {
        for (const auto &[name, id] : available_products)
            if (selected_products.count(id)) {
                try {
                    analyzer.analyze(id, false);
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
                if (links.size() != 1)
                    fail("Executable static dependencies must form one non-branching chain: " +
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
    const auto &primary = analyzer.analyze(selected_id, false);
    if (!o.public_header_preludes.empty()) {
        if (!export_headers || o.multiple_products || converted.size() != 1 || primary.cxx ||
            primary.dynamic || primary.executable || has_fetch || !binaries.empty() || package_map ||
            o.narrow_target_path || o.export_dependency_headers || resource_plan ||
            (!staged_output && !o.print_manifest))
            fail("--public-header-prelude requires a standalone static C library with exact exported headers.");
        validate_prelude_exports(exports);
    }

    if (!o.preserve_compiler_flags.empty() &&
        ((o.multiple_products && !inferred_module_product) || converted.size() != 1 || primary.dynamic || primary.executable ||
         (!staged_output && !o.print_manifest)))
        fail("--preserve-compiler-flag requires one staged or preview static source library without source dependencies.");

    std::set<std::string> public_roots = o.multiple_products ? selected_products
        : std::set<std::string>{selected_id};
    std::set<std::string> public_dependency_headers;
    auto staged_public_headers = installed_header_groups;
    if (!installed_header_groups.empty()) {
        if (converted.size() != installed_header_groups.size()) fail("Installed public header graph did not match converted targets.");
        for (const auto &[id, headers] : installed_header_groups) {
            const auto &node = converted.at(id);
            if (node.cxx || node.dynamic || node.executable || !node.object_artifacts.empty() ||
                node.headers != auxiliary / node.name)
                fail("Installed public header graph requires ordinary local static C targets.");
            for (const auto &[name, source] : headers) reject_exclusion(source, "installed public header");
        }
    }
    const std::string umbrella_name = "_cmake2spm_umbrella.h";
    std::map<std::string, fs::path> original_public_headers;
    SourceHeaderLinkSites public_source_links;
    std::map<std::string, ScopedPrivateHeaderNode> private_nodes;
    std::map<std::string, std::map<fs::path, fs::path>> private_headers;
    NarrowLayoutPlan narrow_layout;
    std::set<std::string> selected_private_products;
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
            const auto caller = read_local_target(caller_id).value();
            for (const auto &link : caller.value("linkLibraries", Json::array())) {
                if (!is_proven_public_source_link(caller, link)) continue;
                const auto id = link.at("id").get<std::string>();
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
        if (public_dependency_headers.empty() && public_source_links.empty() && !inferred_private_only)
            fail("No direct PUBLIC CMake link with publishable dependency headers was found.");
        // Separate selected implementation targets from the public graph. Other
        // products must retain their PRIVATE edges, even when those targets are
        // also independently available as products.
        if (o.multiple_products && o.narrow_target_path &&
            std::any_of(narrow_private_sites.begin(), narrow_private_sites.end(),
                        [&](const auto &entry) { return public_roots.count(entry.first.second); })) {
            selected_private_products = selected_private_source_products(
                direct_dependencies, public_source_links, narrow_private_sites, public_roots);
            for (const auto &id : selected_private_products) {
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
        Strings pending = o.multiple_products ? Strings(selected_products.begin(), selected_products.end())
                                              : Strings{selected_id};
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
                ? "Selected library must reach at least one static target from the declared FetchContent source."
                : o.auto_fetchcontent
                    ? "Selected library must reach at least one static target per acquired FetchContent source."
                    : "Selected library must reach at least one static target per supplied FetchContent source.");
    }
    for (const auto &[file, destination] : staged_sources)
        if (!used_generated_sources.count(file))
            fail("Generated source is not compiled by the selected target graph: " +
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
        converted.size() > (o.multiple_products ? product_ids.size() : 1))
        narrow_hidden_targets = infer_private_hidden_targets(converted,
            o.multiple_products ? selected_products : std::set<std::string>{selected_id},
            narrow_private_links, direct_dependencies);
    const bool narrow_hidden_graph = !narrow_hidden_targets.empty();
    if (narrow_hidden_graph) {
        std::set<fs::path> module_names;
        for (const auto &[id, target] : converted)
            if (!module_names.insert(portable_key(target.name)).second)
                fail("--narrow-target-path requires distinct target names ignoring case: " + target.name);
    }
    const bool needs_auxiliary = !narrow_public_graph && (o.multiple_products
        ? std::any_of(converted.begin(), converted.end(), [&](const auto &entry) {
              return !entry.second.executable && narrow_hidden_targets.count(entry.first) == 0 &&
                     entry.second.headers.parent_path() == auxiliary;
          })
        : generate_module || export_headers || !installed_header_groups.empty() || (converted.size() > 1 && !narrow_hidden_graph));
    if (!o.print_manifest && needs_auxiliary && exists_any(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    resource_compatibility.validate_targets(o.module_name, binaries, converted, converted_sources);
    for (const auto &[id, target] : converted)
        if (!target.executable) reject_exclusion(target.headers, "public header directory");
    if (o.narrow_target_path) {
        std::vector<fs::path> narrow_public_header_roots;
        if (narrow_hidden_graph)
            for (const auto &[id, target] : converted)
                if (narrow_hidden_targets.count(id) == 0 && !target.executable)
                    narrow_public_header_roots.push_back(portable_key(target.headers));
        if (has_fetch || !binaries.empty() || package_map || needs_auxiliary ||
            resource_plan || !o.target_excludes.empty() ||
            (!o.generated_headers.empty() && !inferred_public_configured_graph) ||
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
                portable_key, private_nodes, selected_private_products,
                build_root, inferred_public_configured_graph ? configured_header_proofs : std::map<std::string, std::set<fs::path>>{});
        }
        apply_narrow_target_layout(root, converted, {
            o.multiple_products, narrow_hidden_graph, narrow_public_graph,
            narrow_hidden_targets, narrow_private_links, direct_dependencies,
            private_nodes, private_headers, narrow_public_header_roots
        }, narrow_layout, portable_key);
    }
    if (!selected_private_products.empty()) {
        reject_exclusion(private_product_directory, "private product facade directory");
        plan_private_product_facades(root, private_product_directory, converted, selected_private_products,
                                     private_headers, staged_public_headers, public_roots, product_ids,
                                     narrow_layout.module_maps, private_product_facades, portable_key);
    }
    if ((staged_output || automatic_localization) && converted.size() == 1 && !primary.executable && !primary.dynamic &&
        !has_fetch && binaries.empty()) {
        const auto directories = localized_strings_directories(root);
        const bool infer = automatic_localization && primary.directory == "." && !resource_plan && !package_map &&
            !directories.empty() && protect_localization_inputs(exclusions, configuration,
                read_reply(reply_file(reply, entries.at(selected_id))), reply, root, cmake_root);
        for (const auto &path : directories) {
            const auto key = portable_key(path);
            if (primary.directory != "." && !within(portable_key(primary.directory), key)) continue;
            if (within("swiftpmresources", key) || exclusions.overlaps(path))
                continue;
            const auto name = path.generic_string();
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_./+ -]+"))) continue;
            if (infer && exclusions.infer_localized_strings(path)) {
                std::cerr << "Excluded unreferenced localized strings from SwiftPM target scanning: " << swift(name) << "\n";
                continue;
            }
            if (staged_output)
                std::cerr << "SwiftPM may scan localized strings in " << swift(name)
                          << " and require defaultLocalization. If they are not SwiftPM resources, rerun with "
                          << "--target-exclude " << swift(name) << " to keep the files without scanning them.\n";
        }
    }
    std::string explicit_header_map;
    if (o.auto_module_header || !o.module_header.empty()) {
        if (o.auto_module_header && !o.module_header.empty())
            fail("--auto-module-header and --module-header are mutually exclusive.");
        if ((o.multiple_products && !inferred_module_product) || converted.size() != 1 || primary.cxx || primary.dynamic ||
            primary.executable || has_fetch || !binaries.empty() || package_map || needs_auxiliary ||
            resource_plan || o.narrow_target_path || o.export_dependency_headers ||
            (!staged_output && !o.print_manifest) || !o.generated_headers.empty() ||
            !o.generated_sources.empty() || !o.prebuilt_headers.empty())
            fail("Module entry header options require a standalone static C library with an existing public header directory.");
        if (o.auto_module_header) {
            const auto entry = infer_single_c_entry_header(primary.headers);
            if (!entry)
                fail("--auto-module-header could not prove one C entry header covering the public include directory; use --module-header with a known entry header.");
            o.module_header = entry->generic_string();
        }
        const auto map_path = primary.headers / "module.modulemap";
        reject_exclusion(primary.headers / o.module_header, "explicit module header");
        reject_exclusion(map_path, "explicit module map");
        explicit_header_map = explicit_module_header_map(root, primary, o.module_header);
    }
    const auto output = render_manifest(root, package_name, converted, primary, c_dialect, cxx_standard,
                                        mappings, o.resources, macos_minimum, !o.configured_resources.empty(),
                                        product_ids, exclusions.entries(), ios ? ios->minimum : std::string{});
    for (const auto &[bundle, inputs] : archives_to_pack) {
        fs::create_directories(bundle.parent_path());
        // Capture an ordinary reference: C++17 cannot capture a structured
        // binding directly (Clang otherwise accepts it as a C++20 extension).
        const auto &archive = inputs.archive;
        const auto inferred = std::find_if(inferred_archives.begin(), inferred_archives.end(),
            [&archive](const auto &entry) { return archive == entry.second.archive; });
        if (inferred != inferred_archives.end()) {
            // Copy the declared headers only, not the whole source include directory.
            const TempDirectory selected_headers;
            for (const auto &file : inferred->second.exported_headers) {
                fs::create_directories((selected_headers.path / file).parent_path());
                fs::copy_file(inputs.headers / file, selected_headers.path / file);
            }
            if (inferred->second.generated_modulemap.empty())
                fs::copy_file(inputs.headers / "module.modulemap", selected_headers.path / "module.modulemap");
            else
                create_file(selected_headers.path / "module.modulemap", inferred->second.generated_modulemap);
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
    if (!explicit_header_map.empty())
        create_file(primary.headers / "module.modulemap", explicit_header_map);
    if (resource_plan) resource_plan->write_target(root);
    write_source_package_files({
        root, manifest, auxiliary, header_root, private_product_directory,
        needs_auxiliary, narrow_public_graph, narrow_public_cxx,
        narrow_hidden_targets.size(), !private_nodes.empty(),
        generate_module, export_headers, o.multiple_products,
        modulemap, umbrella_name, selected_id, exports, converted, staged_public_headers,
        public_roots, narrow_layout, private_product_facades, !installed_header_groups.empty(), o.public_header_preludes
    }, output);
}

} // namespace cmake2spm
