#include "native_linux_libraries.hpp"
#include "installed_threads_probe.hpp"
#include "configured_headers.hpp"
#include "target_graph.hpp"
#include "fetched_public_headers.hpp"
#include "forwarded_source_graph.hpp"
#include "native_zlib.hpp"
#include "public_header_fileset.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <string_view>
#include <utility>

namespace cmake2spm {

const Target &TargetGraphAnalyzer::analyze(const std::string &id, bool object_edge) {
    auto &converted = state.converted;
    const auto &entries = context.selection.entries;
    const auto &o = context.binary.options;
    const auto &reply = context.compilation.reply;
    const auto &selected_products = context.selection.selected_products;
    const auto &selected_id = context.selection.selected_id;
    const auto &ios = context.binary.ios;
    const bool mapped_ios = context.binary.mapped_ios;
    const bool has_fetch = context.compilation.has_fetch;
    const bool fetch_header_executable = context.compilation.fetch_header_executable;
    const auto &cmake_root = context.compilation.cmake_root;
    const auto &build_root = context.compilation.build_root;
    const auto &fetched = context.binary.fetched;
    auto &fetched_ids = state.fetched_ids;
    auto &fetch_generated_include = state.fetch_generated_include;
    const bool reused_ios_bundle = context.binary.reused_ios_bundle;
    const bool uses_dynamic_macos_bundle = context.binary.uses_dynamic_macos_bundle;
    auto &names = binary_state.names;
    const auto &root = context.binary.root;
    const auto &auxiliary = context.auxiliary;
    auto &product_header_roots = state.product_header_roots;
    const auto &header_root = context.header_root;
    const auto &package_map = context.package_map;
    const auto &binaries = context.binary.binaries;
    const auto &supplied_headers = context.supplied_headers;
    auto &used_header_utilities = state.used_header_utilities;
    const auto &binary_context = context.binary;
    const auto &has_interface_proof = context.has_interface_proof;
    auto &public_interface_nodes = state.public_interface_nodes;
    const auto &prove_header_only_interface = context.prove_header_only_interface;
    const auto &abstract_entries = context.selection.abstract_entries;
    const auto &inferred_archives = context.compilation.inferred_archives;
    const auto &raw_binary_paths = context.raw_binary_paths;
    auto &processed_forwarder = state.processed_forwarder;
    auto &executable_header_link_site = state.executable_header_link_site;
    auto &executable_header_root = state.executable_header_root;
    auto &executable_header_owner = state.executable_header_owner;
    auto &mapped_package_id = state.mapped_package_id;
    auto &system_sqlite3_id = state.system_sqlite3_id;
    const auto &configuration = context.configuration;
    auto &system_zlib_id = state.system_zlib_id;
    auto &narrow_private_links = state.narrow_private_links;
    auto &narrow_private_sites = state.narrow_private_sites;
    auto &public_binary_headers = compilation_state.public_binary_headers;
    auto &public_implicit_xcframework_headers = compilation_state.public_implicit_xcframework_headers;
    auto &verified_implicit_xcframework_headers = compilation_state.verified_implicit_xcframework_headers;
    auto &fetch_link_graph = state.fetch_link_graph;
    const auto &generator = context.generator;
    const auto &approved_headers = context.compilation.approved_headers;
    const auto &staged_sources = context.compilation.staged_sources;
    const auto &compilation_context = context.compilation;
    auto &direct_dependencies = state.direct_dependencies;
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
    const auto entry = entries.find(id);
    if (entry == entries.end()) fail("A linked target is not an in-tree build target: " + id);
    const auto target = read_reply(reply_file(reply, entry->second));
    Target result;
    const bool published = o.multiple_products && selected_products.count(id);
    result.name = !o.multiple_products && id == selected_id ? o.module_name : target.at("name").get<std::string>();
    const auto type = target.at("type").get<std::string>();
    const bool independent_inferred_product = published && !inferred_archives.empty();
    if (ios && ((!mapped_ios && id != selected_id && !independent_inferred_product) || type != "STATIC_LIBRARY" || object_edge ||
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
            const auto entry_source = resolved_fetch_cmake_source(snapshot.source, snapshot.build,
                                                                  target_source, target_build);
            const auto expected_source = snapshot.cmake_source.empty() ? snapshot.source : snapshot.cmake_source;
            if (snapshot.binary_only || origin || !entry_source ||
                (!snapshot.infer_source_subdir && *entry_source != expected_source) || id == selected_id)
                fail("FetchContent target does not match the staged source and expected build directory.");
            if (!o.fetch_generated_headers.empty() && target_build != snapshot.build)
                fail("Generated FetchContent headers require the root dependency build directory.");
            auto &owners = fetched_ids[snapshot.source];
            if (!owners.empty()) {
                if (!o.fetch_generated_headers.empty())
                    fail("Generated FetchContent headers require one compiled owner per declared source.");
                // A supplied source can infer its CMake entry directory from
                // the evaluated target. Additional targets must prove that
                // same entry, not an unrelated configure in the checkout.
                if (snapshot.infer_source_subdir) {
                    const auto owner = read_reply(reply_file(reply, entries.at(*owners.begin())));
                    const auto &owner_paths = owner.at("paths");
                    const auto owner_source = fs::weakly_canonical(cmake_root / owner_paths.at("source").get<std::string>());
                    const auto owner_build = fs::weakly_canonical(build_root / owner_paths.at("build").get<std::string>());
                    if (resolved_fetch_cmake_source(snapshot.source, snapshot.build, owner_source, owner_build) != entry_source)
                        fail("FetchContent targets disagree on the evaluated CMake source entry.");
                }
            }
            if (!owners.insert(id).second)
                fail("Duplicate compiled FetchContent target identity.");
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
    const auto header_proof = context.configured_header_proofs.find(id);
    const auto *proven_build_headers = header_proof == context.configured_header_proofs.end() ? nullptr : &header_proof->second;
    if (o.auto_xcframework && !context.configured_header_proofs.empty()) {
        bool has_build_include = false;
        for (const auto &group : target.at("compileGroups"))
            for (const auto &include : group.value("includes", Json::array()))
                if (within(build_root, fs::weakly_canonical(include.at("path").get<std::string>())))
                    has_build_include = true;
        if (has_build_include && !proven_build_headers)
            fail("Automatic configured XCFramework headers must belong to their direct source owner.");
        if (proven_build_headers)
            read_private_configured_includes(target, root, build_root, *proven_build_headers);
    }
    if (context.installed_header_groups.count(id)) {
        result.headers = auxiliary / result.name;
    } else if (o.multiple_products) {
        if (type != "EXECUTABLE") {
            result.headers = published && populated(target, "interfaceIncludes")
                ? read_public_include(target, root, build_root, proven_build_headers) : auxiliary / result.name;
            if (result.headers.parent_path() != auxiliary) {
                for (const auto &other : product_header_roots)
                    if (within(result.headers, other) || within(other, result.headers))
                        fail("Overlapping public header directories in multiple-product conversion: " + result.name);
                product_header_roots.insert(result.headers);
            }
        }
    } else {
        result.headers = id == selected_id
            ? (o.auto_headers ? read_public_include(target, root, build_root, proven_build_headers) : header_root)
            : auxiliary / result.name;
    }

    if (o.auto_headers && !context.installed_header_groups.count(id) &&
        !result.headers.empty() && result.headers.parent_path() != auxiliary &&
        private_fileset_overlaps_public_root(target, cmake_root, result.headers))
        fail("Cannot infer exact PUBLIC headers from overlapping PRIVATE HEADERS file sets: " + result.name);

    if (has_fetch && o.multiple_products && published &&
        std::any_of(fetched.begin(), fetched.end(), [&](const auto &snapshot) {
            return within(snapshot.source, result.headers) || within(result.headers, snapshot.source);
        }))
        fail("Multiple-product FetchContent cannot publish a fetched source include directory: " + result.name);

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
        if (id == context.built_header_utilities.owner && context.built_header_utilities.ids.count(dependency)) {
            ignored_utilities.insert(dependency);
            const auto utility = read_reply(reply_file(reply, entries.at(dependency)));
            const auto name = utility.at("name").get<std::string>();
            if (const auto declared = supplied_headers.find(name); declared != supplied_headers.end()) {
                used_header_utilities.insert(name);
                required_prebuilt_headers.insert(declared->second.begin(), declared->second.end());
            }
            continue;
        }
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
    TargetBinaryLinks target_binary_links;
    auto &used_raw_links = target_binary_links.used_raw_links;
    std::set<fs::path> raw_bundle_headers;
    std::map<fs::path, std::size_t> forwarded_raw_headers;
    auto &binary_links = target_binary_links.binary_links;
    auto &outward_binary_includes = target_binary_links.outward_binary_includes;
    std::map<fs::path, std::pair<std::size_t, bool>> inherited_binary_includes;
    auto &implicit_xcframework_headers = target_binary_links.implicit_xcframework_headers;
    std::set<fs::path> inherited_implicit_xcframework_headers;
    std::set<std::size_t> mapped_link_sites, fetch_link_sites;
    std::map<std::string, std::size_t> fetch_direct_link_sites;
    std::set<std::string> fetch_interface_links;
    std::map<fs::path, bool> mapped_includes;
    fs::path system_sqlite_include;
    std::optional<std::pair<fs::path, std::size_t>> native_zlib_include;
    std::set<std::string> private_interface_links, forwarded_interfaces, forwarded_leaves, forwarded_roots;
    const auto public_compile = target.value("interfaceCompileDependencies", Json::array());
    TargetBinaryLinker binary_linker(binary_context, binary_state, target_binary_links,
                                    target, id, type, object_edge, result, public_compile);
    std::set<std::string> public_header_dependencies;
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
    for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"}) {
        for (const auto &link : target.value(key, Json::array())) {
            if (link.contains("id")) {
                const auto dependency_id = link.at("id").get<std::string>();
                const auto abstract = abstract_entries.find(dependency_id);
                if (abstract != abstract_entries.end()) {
                    if (public_header_dependencies.count(dependency_id)) continue;
                    if (const auto inferred = inferred_archives.find(dependency_id);
                        inferred != inferred_archives.end() && inferred->second.owners.count(id)) {
                        const auto &archive = inferred->second.archive;
                        if (std::string_view(key) != "linkLibraries") {
                            if (!used_raw_links.count(archive))
                                fail("Expected the direct link before its inferred archive interface.");
                            continue;
                        }
                        const auto inferred_key = "file:" + archive.lexically_relative(root).generic_string();
                        const auto headers = binary_linker.add_raw(archive, inferred_key);
                        if (!forwarded_raw_headers.emplace(headers, link.at("backtrace").get<std::size_t>()).second)
                            fail("Ambiguous inferred archive header root.");
                        continue;
                    }
                    const auto imported = read_reply(reply_file(reply, abstract->second));
                    std::set<std::string> checked_forwarders;
                    std::function<bool(const Json &)> forwards_compiled = [&](const Json &node) {
                        for (const auto &edge : node.value("interfaceLinkLibraries", Json::array())) {
                            const auto child = edge.value("id", "");
                            if (edge.contains("fragment") || entries.count(child)) return true;
                            if (!o.forward_private_interfaces || !abstract_entries.count(child) ||
                                !checked_forwarders.insert(child).second) continue;
                            const auto nested = read_reply(reply_file(reply, abstract_entries.at(child)));
                            if (nested.value("type", "") == "INTERFACE_LIBRARY" &&
                                !nested.value("imported", false) && forwards_compiled(nested)) return true;
                        }
                        return false;
                    };
                    const bool forwards_compiled_link = forwards_compiled(imported);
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
                            const bool nested_wrapper = std::any_of(links.begin(), links.end(), [&](const Json &edge) {
                                const auto child = edge.value("id", "");
                                if (!abstract_entries.count(child)) return false;
                                const auto node = read_reply(reply_file(reply, abstract_entries.at(child)));
                                return node.value("type", "") == "INTERFACE_LIBRARY" && !node.value("imported", false);
                            });
                            const bool ios_tree_forwarding = mapped_ios && reused_ios_bundle && o.auto_xcframework &&
                                id == selected_id && !o.multiple_products && (links.size() > 1 || nested_wrapper) &&
                                cmake_root == root && !package_map && !has_fetch &&
                                (o.generated_headers.empty() || !context.configured_header_proofs.empty()) &&
                                o.generated_sources.empty() &&
                                (o.prebuilt_headers.empty() || !context.configured_header_proofs.empty());
                            const auto add_local_leaf = [&](const std::string &leaf) {
                                if ((mapped_ios && !ios_tree_forwarding) || !entries.count(leaf)) reject();
                                const auto actual = read_reply(reply_file(reply, entries.at(leaf)));
                                const auto &paths = actual.at("paths");
                                const auto owner = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                const auto output = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                if (actual.at("type") != "STATIC_LIBRARY" || !within(cmake_root, owner) ||
                                    !within(build_root, output) || within(build_root / "_deps", output))
                                    reject();
                                const auto fields = {"dependencies", "orderDependencies", "objectDependencies",
                                                     "linkLibraries", "interfaceLinkLibraries", "compileDependencies",
                                                     "interfaceCompileDependencies", "archive"};
                                // A forwarded leaf may have only explicitly mapped, proven
                                // configure-generated utility inputs. analyze() still checks
                                // each order-only edge and each staged header's direct consumer.
                                const bool macos_utility_graph = !ios && o.auto_xcframework && o.export_dependency_headers &&
                                    !o.multiple_products && !has_fetch && !package_map && !binaries.empty() &&
                                    !uses_dynamic_macos_bundle && cmake_root == root;
                                const auto leaf_proof = context.configured_header_proofs.find(leaf);
                                const bool proven_utility_only = (ios_tree_forwarding || macos_utility_graph) &&
                                    !o.prebuilt_headers.empty() && leaf_proof != context.configured_header_proofs.end() &&
                                    context.has_utility_interface_proof(actual.at("name").get<std::string>()) &&
                                    prove_forwarded_utility_leaf(actual, [&](const std::string &id) {
                                        if (!entries.count(id)) return false;
                                        const auto node = read_reply(reply_file(reply, entries.at(id)));
                                        const auto mapping = supplied_headers.find(node.value("name", ""));
                                        if (node.value("type", "") != "UTILITY" || mapping == supplied_headers.end()) return false;
                                        return std::all_of(mapping->second.begin(), mapping->second.end(), [&](const fs::path &file) {
                                            return leaf_proof->second.count(build_root / file.lexically_relative(root));
                                        });
                                    });
                                if (!proven_utility_only && std::any_of(fields.begin(), fields.end(), [&](const char *field) {
                                        return populated(actual, field);
                                    })) {
                                    // Preserve the conservative single-leaf restrictions in
                                    // binary/fetched compositions. In source-only mode, prove
                                    // the complete PRIVATE graph before flattening the wrapper.
                                    if (has_fetch || !binaries.empty() || package_map) reject();
                                    const auto descendants = prove_forwarded_source_graph(leaf,
                                        [&](const std::string &child) -> std::optional<Json> {
                                            if (!entries.count(child) || abstract_entries.count(child)) return {};
                                            const auto node = read_reply(reply_file(reply, entries.at(child)));
                                            if (!has_interface_proof(node.at("name").get<std::string>())) return {};
                                            const auto &paths = node.at("paths");
                                            const auto src = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                            const auto out = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                            if (!within(cmake_root, src) || !within(build_root, out) ||
                                                within(build_root / "_deps", out)) return {};
                                            return node;
                                        });
                                    if (!descendants) reject();
                                    // A shared transitive static target has one proven
                                    // identity and is compiled once. A root that is
                                    // also a descendant (or a direct link) still
                                    // changes the explicit archive sequence.
                                    for (const auto &child : *descendants) {
                                        if (direct.count(child) || forwarded_roots.count(child)) reject();
                                        forwarded_leaves.insert(child);
                                    }
                                }
                                add_dependency(leaf, analyze(leaf, false));
                            };
                            // Named imported leaves must have a proven local static
                            // mapping. Raw, remote and dynamic imports are not tree leaves.
                            const auto mapped_static_leaf = [&](const std::string &, const Json &node) {
                                if (!node.value("imported", false) || node.value("type", "") != "STATIC_LIBRARY" ||
                                    !plain_imported_library(node)) return false;
                                const auto mapped = binaries.find(node.at("name").get<std::string>());
                                return mapped != binaries.end() && mapped->second.url.empty();
                            };
                            const auto add_forwarded_leaf = [&](const std::string &leaf) {
                                if (direct.count(leaf) || !forwarded_leaves.insert(leaf).second)
                                    reject();
                                forwarded_roots.insert(leaf);
                                if (const auto abstract_leaf = abstract_entries.find(leaf);
                                    abstract_leaf != abstract_entries.end()) {
                                    const auto actual = read_reply(reply_file(reply, abstract_leaf->second));
                                    if (!mapped_static_leaf(leaf, actual)) reject();
                                    binary_linker.add_named(actual, binaries.at(actual.at("name").get<std::string>()), leaf,
                                                           link.at("backtrace").get<std::size_t>(), true);
                                } else {
                                    add_local_leaf(leaf);
                                }
                            };
                            // Flatten an exact project-owned wrapper tree, with source
                            // leaves and independently proven local Apple static binary leaves.
                            if (nested_wrapper) {
                                if ((mapped_ios && !ios_tree_forwarding) || has_fetch || package_map) reject();
                                const auto leaves = prove_forwarded_interface_tree(dependency_id,
                                    [&](const std::string &child) -> std::optional<Json> {
                                        const auto &nodes = abstract_entries.count(child) ? abstract_entries : entries;
                                        if (!nodes.count(child)) return {};
                                        const auto node = read_reply(reply_file(reply, nodes.at(child)));
                                        if (node.value("imported", false)) return node;
                                        const auto name = node.at("name").get<std::string>();
                                        const bool candidate_utility_leaf = node.value("type", "") == "STATIC_LIBRARY" &&
                                            !o.prebuilt_headers.empty() && context.configured_header_proofs.count(child) &&
                                            context.has_utility_interface_proof(name);
                                        if (!has_interface_proof(name) && !candidate_utility_leaf) return {};
                                        const auto &paths = node.at("paths");
                                        const auto src = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                        const auto out = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                        if (!within(cmake_root, src) || !within(build_root, out) ||
                                            within(build_root / "_deps", out)) return {};
                                        return node;
                                    }, [&](const std::string &leaf, const Json &node) {
                                        if (!mapped_static_leaf(leaf, node)) return false;
                                        const auto &binary = binaries.at(node.at("name").get<std::string>());
                                        return binary.path.extension() == ".xcframework" && binary.archive_headers.empty() &&
                                               !binary.linux_artifact && !binary.ios_dynamic_framework &&
                                               !binary.macos_dynamic_framework;
                                    });
                                if (!leaves) reject();
                                for (const auto &leaf : *leaves) add_forwarded_leaf(leaf);
                                private_interface_links.insert(dependency_id);
                                processed_forwarder = true;
                                continue;
                            }
                            // A flat wrapper may forward distinct local static source
                            // leaves and named local static binary mappings.
                            // Each imported archive is independently verified against
                            // its slice; iOS reuse is limited to a selected source/binary
                            // graph. Raw and remote mixtures remain unsupported.
                            if (links.size() > 1) {
                                if ((mapped_ios && !ios_tree_forwarding) || populated(imported, "interfaceIncludes") ||
                                    compile.size() != links.size())
                                    reject();
                                for (const auto &edge : links) {
                                    if (!edge.contains("id") || edge.contains("fragment") ||
                                        !is_direct_link(imported, edge) || !same_edge(compile, edge))
                                        reject();
                                    const auto leaf = edge.at("id").get<std::string>();
                                    add_forwarded_leaf(leaf);
                                }
                                private_interface_links.insert(dependency_id);
                                processed_forwarder = true;
                                continue;
                            }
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
                                const auto headers = binary_linker.add_raw(raw->first, raw->second);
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
                            forwarded_roots.insert(leaf);
                            const auto abstract_leaf = abstract_entries.find(leaf);
                            if (abstract_leaf != abstract_entries.end()) {
                                const auto actual = read_reply(reply_file(reply, abstract_leaf->second));
                                if (!actual.value("imported", false))
                                    reject();
                                const auto mapped = binaries.find(actual.at("name").get<std::string>());
                                if (mapped == binaries.end() || !mapped->second.url.empty() ||
                                    actual.at("type") != "STATIC_LIBRARY" || !plain_imported_library(actual))
                                    reject();
                                binary_linker.add_named(actual, mapped->second, leaf,
                                                      link.at("backtrace").get<std::size_t>(), true);
                                private_interface_links.insert(dependency_id);
                                processed_forwarder = true;
                                continue;
                            }
                            add_local_leaf(leaf);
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
                            binary_linker.add_named(imported, mapping->second, dependency_id, site, false);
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
                        if (name == "ZLIB::ZLIB" && o.probe_native_zlib && !has_fetch &&
                            selected_products.size() == 1 && id == selected_id && !object_edge &&
                            !o.narrow_target_path && populated(target, "compileGroups") &&
                            std::all_of(target.at("compileGroups").begin(), target.at("compileGroups").end(),
                                [](const Json &group) { return group.value("language", "") == "C"; }) &&
                            direct_private_native_zlib_edge(target, link)) {
                            if (std::string_view(key) == "linkLibraries") {
                                if (!system_zlib_id.empty()) fail("Duplicate direct native ZLIB linkage.");
                                native_zlib_include.emplace(verify_native_zlib(imported, build_root,
                                    configuration.at("name").get<std::string>()),
                                    link.at("backtrace").get<std::size_t>());
                                libraries.push_back(".linkedLibrary(\"z\")");
                                system_zlib_id = dependency_id;
                            } else if (system_zlib_id != dependency_id || !native_zlib_include)
                                fail("Native ZLIB interface must match its direct PRIVATE link.");
                            continue;
                        }
                        if (name == "Threads::Threads" && !has_fetch && !is_fetched && binaries.empty() && !package_map &&
                            !object_edge && object_ids.empty() && cmake_root == root &&
                            !o.private_interfaces && !o.public_interface_headers && !o.forward_private_interfaces && o.extra_libraries.empty() &&
                            !o.stage_dir.empty() && verify_native_libc_threads_link(configuration, target,
                                abstract->second, imported, link, root, build_root)) {
                            // This exact native glibc link has no CMake usage
                            // requirements or extra linker input to translate.
                            // The proof also permits a source dependency leaf;
                            // all other graph edges retain normal validation.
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
                    if (has_fetch && dependency_id == selected_id && (is_fetched || !o.multiple_products))
                        fail("FetchContent library may not link the selected root.");
                    const auto &source_dep = analyze(dependency_id, false);
                    const bool dependency_is_fetched = std::any_of(fetched_ids.begin(), fetched_ids.end(),
                        [&](const auto &source) { return source.second.count(dependency_id) != 0; });
                    if (is_fetched && !dependency_is_fetched)
                        fail("A FetchContent library may not link back into project-owned code.");
                    if (has_fetch && o.multiple_products && !is_fetched) {
                        // Prove the complete local PUBLIC header closure once
                        // per consumer. Fetched links must remain PRIVATE.
                        bool proven_local_public = false;
                        if (published && !dependency_is_fetched && selected_products.count(dependency_id)) {
                            const auto [proof, inserted] = fetched_public_graph_proofs.try_emplace(id, false);
                            if (inserted)
                                proof->second = proven_fetched_graph_public_source_links(id, selected_products,
                                    [&](const std::string &node) {
                                        return read_reply(reply_file(reply, entries.at(node)));
                                    }, [&](const Json &node) {
                                        return read_public_include(node, root, build_root);
                                    }, [&](const std::string &node) -> std::optional<fs::path> {
                                        if (!entries.count(node) || selected_products.count(node)) return {};
                                        const auto info = read_reply(reply_file(reply, entries.at(node)));
                                        if (info.value("type", "") != "STATIC_LIBRARY" ||
                                            info.value("imported", false) || !info.contains("paths")) return {};
                                        const auto &paths = info.at("paths");
                                        const auto source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
                                        const auto build = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
                                        std::optional<fs::path> owner;
                                        for (const auto &snapshot : fetched) {
                                            if (!within(snapshot.source, source) && !within(snapshot.build, build)) continue;
                                            const auto entry_source = resolved_fetch_cmake_source(snapshot.source, snapshot.build, source, build);
                                            const auto expected_source = snapshot.cmake_source.empty() ? snapshot.source : snapshot.cmake_source;
                                            if (snapshot.binary_only || owner || !entry_source ||
                                                (!snapshot.infer_source_subdir && *entry_source != expected_source)) return {};
                                            owner = snapshot.source;
                                        }
                                        return owner;
                                    });
                            proven_local_public = proof->second && is_proven_public_source_link(target, link);
                        }
                        if (!published || (!dependency_is_fetched && !proven_local_public))
                            fail("Multiple-product FetchContent supports only independent project-owned static libraries and fetched dependencies, or a proven local PUBLIC C/C++ product link.");
                        if (dependency_is_fetched && std::string_view(key) == "linkLibraries" &&
                            (!is_direct_link(target, link) ||
                             !binary_linker.one_edge_at("compileDependencies", dependency_id, link.at("backtrace").get<std::size_t>()) ||
                             !binary_linker.one_edge_at("interfaceLinkLibraries", dependency_id, link.at("backtrace").get<std::size_t>()) ||
                             std::any_of(public_compile.begin(), public_compile.end(), [&](const Json &edge) {
                                 return edge.value("id", "") == dependency_id;
                             })))
                            fail("Multiple-product FetchContent requires a proven direct PRIVATE source link.");
                    }
                    add_dependency(dependency_id, source_dep);
                    if (o.narrow_target_path &&
                        std::string_view(key) == "linkLibraries" && is_direct_link(target, link) &&
                        binary_linker.one_edge_at("compileDependencies", dependency_id, link.at("backtrace").get<std::size_t>()) &&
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
                            exported != public_binary_headers.end() && binary_linker.one_edge_at("compileDependencies", dependency_id, site)) {
                            for (const auto &[path, system] : exported->second) {
                                if (!inherited_binary_includes.emplace(path, std::make_pair(site, system)).second)
                                    fail("Ambiguous inherited XCFramework headers: " + path.string());
                                if (binary_linker.publishes_binary_headers(dependency_id, site)) outward_binary_includes.insert(path);
                            }
                        }
                        if (mapped_ios && binary_linker.one_edge_at("compileDependencies", dependency_id, site)) {
                            if (const auto exported = public_implicit_xcframework_headers.find(dependency_id);
                                exported != public_implicit_xcframework_headers.end()) {
                                for (const auto &headers : exported->second)
                                    if (!implicit_xcframework_headers.emplace(headers,
                                            binary_linker.publishes_binary_headers(dependency_id, site)).second)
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
                const auto headers = binary_linker.add_raw(raw->first, key_name);
                if (!headers.empty()) raw_bundle_headers.insert(headers);
                continue;
            }
            if (fs::path(lib).is_absolute() && fs::path(lib).filename() == "libz.so") {
                if (!verified_linux_raw_zlib_link(target, link, build_root))
                    fail("Unsupported or unverified native Linux zlib link relationship: " + link.dump());
                const std::string setting = ".linkedLibrary(\"z\", .when(platforms: [.linux]))";
                if (std::find(libraries.begin(), libraries.end(), setting) == libraries.end())
                    libraries.push_back(setting);
                continue;
            }
            // CMake preserves the -l spelling when given directly in target_link_libraries.
            if (lib == "pthread" || lib == "-lpthread" || lib == "rt" || lib == "-lrt") {
                if (!verified_linux_system_link(target, link, build_root))
                    fail("Unsupported or unverified native Linux link relationship: " + link.dump());
                const auto name = lib == "-lpthread" ? "pthread" : lib == "-lrt" ? "rt" : lib;
                const auto setting = ".linkedLibrary(" + swift(name) + ", .when(platforms: [.linux]))";
                if (std::find(libraries.begin(), libraries.end(), setting) == libraries.end())
                    libraries.push_back(setting);
                continue;
            }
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
                if (const auto inferred = inferred_archives.find(dependency_id);
                    inferred != inferred_archives.end() && inferred->second.owners.count(id) &&
                    std::string_view(key) == "compileDependencies" && used_raw_links.count(inferred->second.archive))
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
        if (id == context.built_header_utilities.owner && source.value("isGenerated", false) &&
            !source.contains("compileGroupIndex") && context.built_header_utilities.rules.count(file)) continue;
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
    analyze_target_compilation(compilation_context, compilation_state, {
        target, id, type, object_edge, is_fetched, origin, object_ids,
        required_prebuilt_headers, raw_bundle_headers, target_binary_links,
        inherited_binary_includes, inherited_implicit_xcframework_headers, forwarded_raw_headers,
        system_sqlite_include, mapped_includes, mapped_link_sites, fetch_link_sites, fetch_direct_link_sites, native_zlib_include
    }, result);

    if (o.preserve_native_link_libraries && (type != "STATIC_LIBRARY" || object_edge))
        fail("--preserve-native-link-libraries currently supports ordinary static source libraries.");
    if (o.native_implicit_cxx_math && result.cxx) {
        const std::string math = ".linkedLibrary(\"m\")";
        const std::string linux_math = ".linkedLibrary(\"m\", .when(platforms: [.linux]))";
        if (std::find(libraries.begin(), libraries.end(), math) == libraries.end() &&
            std::find(libraries.begin(), libraries.end(), linux_math) == libraries.end())
            libraries.push_back(linux_math);
    }
    if (o.multiple_products || o.narrow_target_path) direct_dependencies.emplace(id, std::move(direct));
    active_path.pop_back();
    active.erase(id);
    return converted.emplace(id, std::move(result)).first->second;
}

} // namespace cmake2spm
