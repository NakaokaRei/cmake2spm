#include "configured_headers.hpp"
#include "forwarded_source_graph.hpp"
#include "public_headers.hpp"
#include "target_selection.hpp"
#include "files.hpp"
#include <functional>
#include <algorithm>

namespace cmake2spm {

TargetSelection select_targets(const Options &o, const Json &configuration,
                               const fs::path &reply, const fs::path &cmake_root,
                               const fs::path &build_root) {
    TargetSelection result;
    auto &entries = result.entries;
    auto &selected_id = result.selected_id;
    auto &available_products = result.available_products;
    auto &selected_products = result.selected_products;
    auto &package_name = result.package_name;
    auto &abstract_entries = result.abstract_entries;
    package_name = o.module_name;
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
    for (const auto &entry : configuration.value("abstractTargets", Json::array())) {
        const auto id = entry.at("id").get<std::string>();
        if (entries.count(id) || !abstract_entries.emplace(id, entry).second)
            fail("Duplicate CMake target ID: " + id);
    }
    return result;
}

std::optional<ConfiguredHeaderPlan> infer_default_configured_headers(const Options &options,
    const Json &configuration, const fs::path &reply, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root, bool use_root_configure_trace) {
    try {
        const auto selected = select_targets(options, configuration, reply, cmake_root, build_root);
        const auto roots = options.multiple_products ? selected.selected_products : std::set<std::string>{selected.selected_id};
        // An unlisted traced header must not be attributed to one of several
        // possible owners. Only use this evidence for the sole concrete root
        // of an otherwise standalone evaluated CMake project.
        const bool trace_standalone = use_root_configure_trace && roots.size() == 1 &&
            selected.entries.size() == 1 && selected.abstract_entries.empty();
        std::set<std::string> generated;
        bool duplicate_owner = false;
        ConfiguredHeaderPlan result;
        std::set<std::string> active, complete;
        std::map<std::string, std::set<std::string>> reachable;
        std::function<bool(const std::string &)> visit = [&](const std::string &id) {
            if (active.count(id)) return false;
            if (complete.count(id)) return true;
            const auto entry = selected.entries.find(id);
            if (entry == selected.entries.end()) return false;
            const auto target = read_reply(reply_file(reply, entry->second));
            if (target.at("type") != "STATIC_LIBRARY" || target.value("imported", false) ||
                populated(target, "archive") || populated(target, "orderDependencies") || populated(target, "objectDependencies"))
                return false;
            const auto &paths = target.at("paths");
            const auto source_dir = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
            const auto build_dir = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
            if (!within(cmake_root, source_dir) || !within(build_root, build_dir) || within(build_root / "_deps", build_dir))
                return false;
            active.insert(id);
            // Direct PUBLIC links are additionally eligible for the scoped
            // source layout; generated public headers remain excluded.
            // Unknown, transitive or opaque compile fragments are not inferred.
            std::map<std::string, Json> direct;
            std::set<std::string> public_direct;
            for (const auto &link : target.value("linkLibraries", Json::array())) {
                if (!link.contains("id") || link.contains("fragment") || !is_direct_link(target, link) ||
                    !direct.emplace(link.at("id").get<std::string>(), link.at("backtrace")).second)
                    return false;
                if (is_proven_public_source_link(target, link)) {
                    public_direct.insert(link.at("id").get<std::string>());
                    result.public_graph = true;
                }
            }
            const auto public_edges = target.value("interfaceCompileDependencies", Json::array());
            if (public_edges.size() != public_direct.size()) return false;
            std::set<std::string> public_seen;
            for (const auto &edge : public_edges) {
                const auto candidate = edge.value("id", "");
                if (!public_direct.count(candidate) || edge.contains("fragment") || edge.contains("fromDependency") ||
                    !edge.contains("backtrace") || edge.at("backtrace") != direct.at(candidate) ||
                    !public_seen.insert(candidate).second) return false;
            }
            for (const auto *key : {"interfaceLinkLibraries", "compileDependencies"}) {
                const auto edges = target.value(key, Json::array());
                if (edges.size() != direct.size()) return false;
                std::set<std::string> seen;
                for (const auto &edge : edges) {
                    const auto candidate = edge.value("id", "");
                    const auto found = direct.find(candidate);
                    if (found == direct.end() || edge.contains("fragment") || edge.contains("fromDependency") ||
                        !edge.contains("backtrace") || edge.at("backtrace") != found->second || !seen.insert(candidate).second)
                        return false;
                }
            }
            for (const auto &[child, site] : direct) {
                if (!visit(child)) return false;
                reachable[id].insert(child);
                reachable[id].insert(reachable[child].begin(), reachable[child].end());
            }
            std::set<std::string> dependencies;
            for (const auto &edge : target.value("dependencies", Json::array())) {
                const auto candidate = edge.value("id", "");
                if (edge.contains("fragment") || !edge.contains("backtrace") ||
                    !dependencies.insert(candidate).second) return false;
                const bool proven = std::any_of(direct.begin(), direct.end(), [&](const auto &link) {
                    return edge.at("backtrace") == link.second &&
                           (candidate == link.first || reachable[link.first].count(candidate));
                });
                if (!proven) return false;
            }
            for (const auto &[child, site] : direct)
                if (!dependencies.count(child)) return false;
            bool has_generated = false;
            for (const auto &source : target.at("sources")) {
                const auto file = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
                if (source.value("isGenerated", false) || within(build_root, file)) has_generated = true;
            }
            bool has_build_include = false;
            for (const auto &group : target.value("compileGroups", Json::array()))
                for (const auto &include : group.value("includes", Json::array()))
                    if (within(build_root, fs::weakly_canonical(include.at("path").get<std::string>())))
                        has_build_include = true;
            if (!has_generated && has_build_include && !trace_standalone)
                // Do not make another product's configured headers reachable
                // through an unproven build include of this product.
                return false;
            if (has_generated || (has_build_include && trace_standalone)) {
                for (const auto &path : infer_configured_headers(target, root, cmake_root, build_root,
                                                                 !trace_standalone, trace_standalone)) {
                    if (!generated.insert(path).second) duplicate_owner = true;
                    result.by_target[id].insert(build_root / path);
                }
            }
            active.erase(id);
            complete.insert(id);
            return true;
        };
        for (const auto &id : roots) if (!visit(id)) return std::nullopt;
        if (generated.empty()) return std::nullopt;
        if (result.public_graph) {
            if (duplicate_owner) return std::nullopt;
            for (const auto &[id, files] : result.by_target) {
                const auto info = read_reply(reply_file(reply, selected.entries.at(id)));
                for (const auto &include : info.value("interfaceIncludes", Json::array())) {
                    const auto path = fs::weakly_canonical(include.at("path").get<std::string>());
                    if (within(build_root, path)) return std::nullopt;
                    for (const auto &file : files)
                        if (within(path, root / file.lexically_relative(build_root))) return std::nullopt;
                }
            }
        }
        result.generated.assign(generated.begin(), generated.end());
        return result;
    } catch (const std::exception &) {
        // This preflight neither stages inputs nor changes the graph. Leave
        // unsupported/ambiguous metadata to the existing conversion checks.
        return std::nullopt;
    }
}

std::optional<ConfiguredHeaderPlan> infer_apple_graph_configured_headers(const Options &options,
    const Json &configuration, const fs::path &reply, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root) {
    try {
        const auto selected = select_targets(options, configuration, reply, cmake_root, build_root);
        ConfiguredHeaderPlan result;
        std::map<fs::path, std::string> owners, traced_owners;
        const auto trace = build_root / "cmake2spm-unknown-archives.jsonl";
        std::set<std::string> active, complete;
        std::function<bool(const std::string &)> visit = [&](const std::string &id) {
            if (active.count(id)) return false;
            if (complete.count(id)) return true;
            const auto entry = selected.entries.find(id);
            if (entry == selected.entries.end()) return false;
            const auto target = read_reply(reply_file(reply, entry->second));
            if (target.at("type") != "STATIC_LIBRARY" || target.value("imported", false) ||
                populated(target, "archive") || populated(target, "objectDependencies") ||
                populated(target, "orderDependencies"))
                return false;
            const auto &paths = target.at("paths");
            const auto source = fs::weakly_canonical(cmake_root / paths.at("source").get<std::string>());
            const auto build = fs::weakly_canonical(build_root / paths.at("build").get<std::string>());
            if (!within(cmake_root, source) || !within(build_root, build) || within(build_root / "_deps", build))
                return false;
            active.insert(id);
            for (const auto &link : target.value("linkLibraries", Json::array())) {
                if (!link.contains("id") || link.contains("fragment") || !is_direct_link(target, link))
                    continue;
                const auto child = link.at("id").get<std::string>();
                // A compile input can belong to a PRIVATE source dependency
                // too. Follow only its evaluated direct edge. Binary leaves
                // are never header producers.
                if (is_proven_public_source_link(target, link)) {
                    if (selected.entries.count(child) && !visit(child)) return false;
                    continue;
                }
                const auto own_edge = [&](const char *key) {
                    const auto edges = target.value(key, Json::array());
                    return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
                        return edge.value("id", "") == child && !edge.contains("fragment") &&
                               !edge.contains("fromDependency") && edge.contains("backtrace") &&
                               edge.at("backtrace") == link.at("backtrace");
                    }) == 1;
                };
                const auto public_edges = target.value("interfaceCompileDependencies", Json::array());
                if (!own_edge("compileDependencies") || !own_edge("interfaceLinkLibraries") ||
                    std::any_of(public_edges.begin(), public_edges.end(), [&](const Json &edge) {
                        return edge.value("id", "") == child;
                    })) continue;
                if (selected.entries.count(child)) {
                    if (!visit(child)) return false;
                    continue;
                }
                if (!options.forward_private_interfaces || !selected.abstract_entries.count(child)) continue;
                const auto wrapper = read_reply(reply_file(reply, selected.abstract_entries.at(child)));
                if (wrapper.value("type", "") != "INTERFACE_LIBRARY" || wrapper.value("imported", false))
                    continue;
                // Use the same structural proof as actual wrapper flattening;
                // the graph converter still verifies each imported leaf's
                // archive, platform, headers and evaluated link provenance.
                const auto leaves = prove_forwarded_interface_tree(child, [&](const std::string &node)
                    -> std::optional<Json> {
                    if (selected.entries.count(node))
                        return read_reply(reply_file(reply, selected.entries.at(node)));
                    if (selected.abstract_entries.count(node))
                        return read_reply(reply_file(reply, selected.abstract_entries.at(node)));
                    return {};
                }, [](const std::string &, const Json &node) {
                    return node.value("imported", false) && node.value("type", "") == "STATIC_LIBRARY";
                });
                if (!leaves) return false;
                for (const auto &leaf : *leaves)
                    if (selected.entries.count(leaf) && !visit(leaf)) return false;
            }
            bool has_build_input = false;
            for (const auto &input : target.at("sources"))
                if (input.value("isGenerated", false) || within(build_root,
                        fs::weakly_canonical(cmake_root / input.at("path").get<std::string>())))
                    has_build_input = true;
            for (const auto &group : target.at("compileGroups"))
                for (const auto &include : group.value("includes", Json::array()))
                    if (within(build_root, fs::weakly_canonical(include.at("path").get<std::string>())))
                        has_build_input = true;
            if (has_build_input) {
                for (const auto &path : infer_configured_headers(target, root, cmake_root, build_root,
                                                                 true, false, trace)) {
                    const auto file = build_root / path;
                    if (!owners.emplace(file, id).second) return false;
                    const auto &sources = target.at("sources");
                    if (std::none_of(sources.begin(), sources.end(), [&](const Json &source) {
                            return fs::weakly_canonical(cmake_root / source.at("path").get<std::string>()) == file;
                        })) traced_owners.emplace(file, id);
                    for (const auto &include : target.value("interfaceIncludes", Json::array())) {
                        const auto directory = fs::weakly_canonical(include.at("path").get<std::string>());
                        if (within(build_root, directory) || within(directory, root / path)) return false;
                    }
                    result.by_target[id].insert(file);
                }
            }
            active.erase(id);
            complete.insert(id);
            return true;
        };
        if (!visit(selected.selected_id) || owners.empty()) return std::nullopt;
        // A file listed by more than one concrete target is not a private
        // input of a unique owner, even if the other target is unselected.
        for (const auto &[id, entry] : selected.entries) {
            const auto target = read_reply(reply_file(reply, entry));
            for (const auto &source : target.value("sources", Json::array())) {
                const auto file = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
                const auto owner = owners.find(file);
                if (owner != owners.end() && owner->second != id) return std::nullopt;
            }
            // An unlisted file has no declaring target. Prove that no other
            // concrete target, even an unselected one, has its include path.
            for (const auto &group : target.value("compileGroups", Json::array()))
                for (const auto &include : group.value("includes", Json::array())) {
                    const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
                    for (const auto &[file, owner] : traced_owners)
                        if (owner != id && within(dir, file)) return std::nullopt;
                }
            for (const auto &include : target.value("interfaceIncludes", Json::array())) {
                const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
                for (const auto &[file, owner] : traced_owners)
                    if (within(dir, file)) return std::nullopt;
            }
        }
        if (!traced_owners.empty()) {
            for (const auto &[id, entry] : selected.abstract_entries) {
                const auto target = read_reply(reply_file(reply, entry));
                for (const auto &include : target.value("interfaceIncludes", Json::array())) {
                    const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
                    for (const auto &[file, owner] : traced_owners)
                        if (within(dir, file)) return std::nullopt;
                }
            }
        }
        for (const auto &[path, id] : owners)
            result.generated.push_back(path.lexically_relative(build_root).generic_string());
        return result;
    } catch (const std::exception &) {
        // No automatic staging is authorized by ambiguous evidence.
        return std::nullopt;
    }
}

ConfiguredHeaderPlan infer_declared_configured_utility_headers(const Options &options,
    const Json &configuration, const fs::path &reply, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root, const PrebuiltHeaderPlan &prebuilt) {
    ConfiguredHeaderPlan result;
    const auto selected = select_targets(options, configuration, reply, cmake_root, build_root);
    std::map<fs::path, std::string> owners;
    std::set<std::string> names;
    for (const auto &[name, files] : prebuilt.supplied)
        if (std::any_of(files.begin(), files.end(), [&](const fs::path &file) {
                return prebuilt.inferred_configured_headers.count(file);
            })) names.insert(name);
    for (const auto &destination : prebuilt.inferred_configured_headers) {
        const auto relative = destination.lexically_relative(root);
        const auto output = build_root / relative;
        const auto reject = [&]() {
            fail("Prebuilt header must already exist or have a proven private configure_file output for its declared utility: " +
                 relative.generic_string());
        };
        if (!within(root, destination) || relative.empty() || output != fs::weakly_canonical(output) ||
            !fs::is_regular_file(output) || exists_any(destination)) reject();
        std::string utility_name;
        for (const auto &[name, files] : prebuilt.supplied)
            if (files.count(destination)) {
                if (!utility_name.empty()) reject();
                utility_name = name;
            }
        if (utility_name.empty()) reject();
        std::string owner;
        for (const auto &[id, entry] : selected.entries) {
            const auto target = read_reply(reply_file(reply, entry));
            if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false)) continue;
            for (const auto &edge : target.value("orderDependencies", Json::array())) {
                if (!edge.contains("backtrace")) continue;
                const auto utility_entry = selected.entries.find(edge.at("id").get<std::string>());
                if (utility_entry == selected.entries.end()) continue;
                const auto utility = read_reply(reply_file(reply, utility_entry->second));
                if (utility.value("type", "") != "UTILITY" || utility.value("name", "") != utility_name)
                    continue;
                const auto &trace = target.at("backtraceGraph");
                const auto &node = trace.at("nodes").at(edge.at("backtrace").get<std::size_t>());
                if (!node.contains("command") ||
                    trace.at("commands").at(node.at("command").get<std::size_t>()) != "add_dependencies") continue;
                if (!owner.empty() || !configured_utility_trace_outputs(target, cmake_root, build_root, names).count(output))
                    reject();
                owner = id;
            }
        }
        if (owner.empty() || !owners.emplace(output, owner).second) reject();
        result.generated.push_back(relative.generic_string());
        result.by_target[owner].insert(output);
    }
    // A different concrete or abstract target may not list or share the
    // inferred private build input, even if it is outside the selected graph.
    const auto verify_owner = [&](const std::string &id, const Json &target) {
        for (const auto &source : target.value("sources", Json::array())) {
            const auto path = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
            if (const auto seen = owners.find(path); seen != owners.end() && seen->second != id)
                fail("Inferred prebuilt configured header belongs to another target.");
        }
        for (const auto &group : target.value("compileGroups", Json::array()))
            for (const auto &include : group.value("includes", Json::array())) {
                const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
                for (const auto &[file, owner] : owners)
                    if (owner != id && within(dir, file))
                        fail("Inferred prebuilt configured header is shared by another target.");
            }
        for (const auto &include : target.value("interfaceIncludes", Json::array())) {
            const auto dir = fs::weakly_canonical(include.at("path").get<std::string>());
            for (const auto &[file, owner] : owners)
                if (within(dir, file)) fail("Inferred prebuilt configured header is public.");
        }
    };
    for (const auto &[id, entry] : selected.entries) verify_owner(id, read_reply(reply_file(reply, entry)));
    for (const auto &[id, entry] : selected.abstract_entries) verify_owner(id, read_reply(reply_file(reply, entry)));
    return result;
}

} // namespace cmake2spm
