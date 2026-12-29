#include "configured_headers.hpp"
#include "public_headers.hpp"

#include "files.hpp"
#include "target_path.hpp"

#include <algorithm>
#include <regex>
#include <stdexcept>

namespace cmake2spm {

bool is_proven_public_source_link(const Json &target, const Json &link) {
    if (!link.contains("id") || link.contains("fragment") || !is_direct_link(target, link)) return false;
    const auto id = link.at("id").get<std::string>();
    const auto own_edge = [&](const char *key) {
        const auto edges = target.value(key, Json::array());
        return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
            return !edge.contains("fragment") && !edge.contains("fromDependency") &&
                   edge.value("id", "") == id && edge.contains("backtrace") &&
                   edge.at("backtrace") == link.at("backtrace");
        }) == 1;
    };
    return own_edge("compileDependencies") && own_edge("interfaceLinkLibraries") &&
           own_edge("interfaceCompileDependencies");
}

bool has_proven_public_link_in_static_source_graph(const std::set<std::string> &roots,
    const std::function<std::optional<Json>(const std::string &)> &read_target) {
    bool public_edge = false;
    Strings pending(roots.begin(), roots.end());
    std::set<std::string> seen;
    while (!pending.empty()) {
        const auto id = std::move(pending.back());
        pending.pop_back();
        if (!seen.insert(id).second) continue;
        const auto node = read_target(id);
        if (!node || node->value("type", "") != "STATIC_LIBRARY" || node->value("imported", false) ||
            populated(*node, "objectDependencies") || populated(*node, "archive"))
            return false;
        for (const auto &link : node->value("linkLibraries", Json::array())) {
            if (!link.contains("id")) continue;
            if (link.contains("fragment") || !is_direct_link(*node, link)) continue;
            pending.push_back(link.at("id").get<std::string>());
            // A PUBLIC chain must begin at a selected product, not inside an
            // unselected PRIVATE implementation. Otherwise retain the existing
            // private-only layout and its validation.
            if (roots.count(id) && is_proven_public_source_link(*node, link)) public_edge = true;
        }
    }
    return public_edge;
}

ScopedSourceLayout infer_scoped_source_layout(const std::set<std::string> &roots,
    const fs::path &root, const fs::path &build_root,
    const std::function<std::optional<Json>(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, std::set<fs::path>> &configured_proofs) {
    // Only change the default for a proven graph with at least one source link.
    // Other graphs keep their existing layout; no conversion attempt or write
    // occurs in this selection step.
    std::map<std::string, Json> replies;
    std::map<std::string, Target> targets;
    std::map<std::string, fs::path> headers;
    std::map<std::string, std::set<std::string>> direct;
    SourceHeaderLinkSites public_links, private_links;
    std::set<std::pair<bool, std::string>> dialects;
    std::set<fs::path> directories, header_paths, module_names, sources;
    Strings pending(roots.begin(), roots.end());
    try {
        const auto directory_available = [&](const fs::path &parent, const fs::path &name) {
            return std::none_of(fs::directory_iterator(parent), fs::directory_iterator(), [&](const auto &entry) {
                return portable_key(entry.path().filename()) == portable_key(name);
            });
        };
        if (!directory_available(root, "SwiftPMPrivateProducts") ||
            !directory_available(root, "SwiftPMHeaders") ||
            !directory_available(root, "SwiftPMPrivateHeaders")) return ScopedSourceLayout::none;
        while (!pending.empty()) {
            const auto id = std::move(pending.back());
            pending.pop_back();
            if (replies.count(id)) continue;
            const auto info = read_target(id);
            if (!info || info->value("type", "") != "STATIC_LIBRARY" || info->value("imported", false) ||
                populated(*info, "objectDependencies") || populated(*info, "archive") ||
                populated(*info, "orderDependencies")) return ScopedSourceLayout::none;
            replies.emplace(id, *info);
            auto &target = targets[id];
            target.name = info->at("name").get<std::string>();
            if (!std::regex_match(target.name, std::regex("[A-Za-z_][A-Za-z0-9_]*")) ||
                !module_names.insert(portable_key(target.name)).second) return ScopedSourceLayout::none;
            const auto groups = info->value("compileGroups", Json::array());
            if (groups.size() != 1) return ScopedSourceLayout::none;
            const auto &group = groups.at(0);
            const auto language = group.value("language", "");
            if (language != "C" && language != "CXX") return ScopedSourceLayout::none;
            target.cxx = language == "CXX";
            const auto standard = group.value("languageStandard", Json::object()).value("standard", "");
            if (populated(group, "defines") || populated(group, "precompileHeaders") ||
                populated(group, "sysroot")) return ScopedSourceLayout::none;
            Strings flags;
            for (const auto &fragment : group.value("compileCommandFragments", Json::array())) {
                const auto tokens = split_flags(fragment.at("fragment").get<std::string>());
                flags.insert(flags.end(), tokens.begin(), tokens.end());
            }
            strip_native_arch(flags);
            validate_compile_standard(target.cxx, standard, target.name);
            const auto dialect = consume_compile_standard(flags, target.cxx, standard, target.name);
            if (!flags.empty() || (target.cxx && dialect != "cxx17" && dialect != "cxx20")) return ScopedSourceLayout::none;
            dialects.emplace(target.cxx, dialect);
            target.headers = read_public_include(*info, root, build_root);
            headers.emplace(id, target.headers);
            std::size_t header_count = 0;
            for (const auto &entry : fs::recursive_directory_iterator(target.headers)) {
                const auto relative = entry.path().lexically_relative(target.headers);
                if (entry.is_symlink() || (!entry.is_directory() && !entry.is_regular_file()) ||
                    !std::regex_match(relative.generic_string(), std::regex("[A-Za-z0-9_./+-]+"))) return ScopedSourceLayout::none;
                if (entry.is_directory()) continue;
                if (!header_extension(entry.path()) ||
                    portable_key(relative) == "_cmake2spm_umbrella.h" ||
                    !header_paths.insert(portable_key(relative)).second) return ScopedSourceLayout::none;
                ++header_count;
            }
            if (!header_count) return ScopedSourceLayout::none;
            std::vector<fs::path> inputs{target.headers.lexically_relative(root)};
            const auto proof = configured_proofs.find(id);
            const auto *approved = proof == configured_proofs.end() ? nullptr : &proof->second;
            const auto configured = approved ? read_private_configured_includes(*info, root, build_root, *approved)
                                             : std::map<fs::path, fs::path>{};
            const auto &source_entries = info->at("sources");
            for (const auto &entry : source_entries) {
                const auto build_input = fs::weakly_canonical(root / entry.at("path").get<std::string>());
                if (approved && approved->count(build_input) && !entry.contains("compileGroupIndex")) continue;
                if (entry.value("isGenerated", false) || entry.value("compileGroupIndex", -1) != 0) return ScopedSourceLayout::none;
                const auto path = (root / entry.at("path").get<std::string>()).lexically_normal();
                if (path != fs::canonical(path) || !within(root, path) || !fs::is_regular_file(path) ||
                    !sources.insert(portable_key(path)).second) return ScopedSourceLayout::none;
                const auto ext = path.extension();
                if (target.cxx ? (ext != ".cpp" && ext != ".cc" && ext != ".cxx") : ext != ".c") return ScopedSourceLayout::none;
                inputs.push_back(path.parent_path().lexically_relative(root));
                target.source_inputs.push_back(path.lexically_relative(root));
            }
            if (target.source_inputs.empty()) return ScopedSourceLayout::none;
            const auto directory = common_target_directory(inputs);
            if (!directory) return ScopedSourceLayout::none;
            for (const auto &[raw, mapped] : configured)
                if (!within(root / *directory, mapped)) return ScopedSourceLayout::none;
            const auto key = portable_key(*directory);
            if (std::any_of(directories.begin(), directories.end(), [&](const auto &other) {
                    return within(other, key) || within(key, other);
                }) || !directory_available(root / *directory, "SwiftPMHeaders") ||
                !directory_available(root / *directory, "SwiftPMPrivateHeaders")) return ScopedSourceLayout::none;
            directories.insert(key);
            auto &edges = direct[id];
            for (const auto &link : info->value("linkLibraries", Json::array())) {
                if (!is_direct_link(*info, link)) return ScopedSourceLayout::none;
                if (link.contains("fragment")) {
                    if (!target.cxx || link.contains("id") || link.at("fragment") != "m" ||
                        !target.libraries.empty()) return ScopedSourceLayout::none;
                    target.libraries.push_back(".linkedLibrary(\"m\")");
                    continue;
                }
                const auto dependency = link.at("id").get<std::string>();
                if (!edges.insert(dependency).second) return ScopedSourceLayout::none;
                const auto site = link.at("backtrace").get<std::size_t>();
                const auto edge_at = [&](const char *key) {
                    const auto candidates = info->value(key, Json::array());
                    return std::count_if(candidates.begin(), candidates.end(), [&](const auto &edge) {
                        return !edge.contains("fragment") && !edge.contains("fromDependency") &&
                               edge.value("id", "") == dependency && edge.contains("backtrace") &&
                               edge.at("backtrace") == link.at("backtrace");
                    }) == 1;
                };
                if (!edge_at("compileDependencies") || !edge_at("interfaceLinkLibraries")) return ScopedSourceLayout::none;
                if (is_proven_public_source_link(*info, link)) public_links.emplace(std::make_pair(id, dependency), site);
                else {
                    const auto public_compile = info->value("interfaceCompileDependencies", Json::array());
                    if (std::any_of(public_compile.begin(), public_compile.end(), [&](const auto &edge) {
                            return edge.value("id", "") == dependency;
                        })) return ScopedSourceLayout::none;
                    private_links.emplace(std::make_pair(id, dependency), site);
                }
                target.dependencies.push_back(dependency);
                pending.push_back(dependency);
            }
            for (const auto &entry : group.value("includes", Json::array())) {
                fs::path include = entry.at("path").get<std::string>();
                if (roots.count(id) && include == target.headers) continue;
                if (const auto staged = configured.find(include); staged != configured.end()) include = staged->second;
                const auto relative = include.lexically_relative(root);
                const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
                if (!target.include_settings.emplace(setting, relative).second) return ScopedSourceLayout::none;
                target.settings.push_back(setting);
            }
        }
        if (dialects.size() != 1 || (public_links.empty() && private_links.empty()))
            return ScopedSourceLayout::none;
        if (!public_links.empty() && !has_proven_public_link_in_static_source_graph(roots, read_target))
            return ScopedSourceLayout::none;
        const auto selected_private = selected_private_source_products(direct, public_links, private_links, roots);
        auto public_roots = roots;
        for (const auto &id : selected_private) {
            public_roots.erase(id);
            if (module_names.count(portable_key(targets.at(id).name + "_cmake2spm_impl"))) return ScopedSourceLayout::none;
        }
        const auto scoped = plan_scoped_private_header_nodes_for_roots(direct, public_links, private_links, public_roots);
        for (const auto &[id, info] : replies) {
            std::set<std::string> declared, reachable;
            for (const auto &edge : info.value("dependencies", Json::array()))
                declared.insert(edge.at("id").get<std::string>());
            Strings work(direct.at(id).begin(), direct.at(id).end());
            while (!work.empty()) {
                auto next = std::move(work.back());
                work.pop_back();
                if (reachable.insert(next).second)
                    work.insert(work.end(), direct.at(next).begin(), direct.at(next).end());
            }
            if (declared != reachable) return ScopedSourceLayout::none;
        }
        const auto &[cxx, dialect] = *dialects.begin();
        validate_narrow_public_header_graph_for_roots(targets, direct, public_links, headers, public_roots,
            cxx ? dialect.substr(3) : std::string{}, root,
            [&](const std::string &id) { return replies.at(id); }, portable_key, scoped, selected_private,
            build_root, configured_proofs);
        return public_links.empty() ? ScopedSourceLayout::private_dependencies
                                    : ScopedSourceLayout::public_dependencies;
    } catch (const std::exception &) {
        return ScopedSourceLayout::none;
    }
}

void validate_narrow_public_header_graph(
    std::map<std::string, Target> &converted,
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const std::map<std::pair<std::string, std::string>, std::size_t> &public_source_links,
    const std::map<std::string, fs::path> &original_public_headers,
    const std::string &selected_id, const std::string &public_cxx_standard, const fs::path &root,
    const std::function<Json(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, ScopedPrivateHeaderNode> &private_nodes) {
    validate_narrow_public_header_graph_for_roots(
        converted, direct_dependencies, public_source_links, original_public_headers,
        {selected_id}, public_cxx_standard, root, read_target, portable_key, private_nodes);
}

void validate_narrow_public_header_graph_for_roots(
    std::map<std::string, Target> &converted,
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_source_links,
    const std::map<std::string, fs::path> &original_public_headers,
    const std::set<std::string> &selected_ids, const std::string &public_cxx_standard, const fs::path &root,
    const std::function<Json(const std::string &)> &read_target,
    fs::path (*portable_key)(const fs::path &),
    const std::map<std::string, ScopedPrivateHeaderNode> &private_nodes,
    const std::set<std::string> &selected_private_products,
    const fs::path &build_root,
    const std::map<std::string, std::set<fs::path>> &configured_proofs) {
    if (selected_ids.empty() ||
        !std::all_of(selected_ids.begin(), selected_ids.end(),
                     [&](const auto &id) { return converted.count(id) != 0 && !private_nodes.count(id); }))
        fail("Expected selected PUBLIC roots in the evaluated source graph.");
    if (!std::all_of(selected_private_products.begin(), selected_private_products.end(),
                     [&](const auto &id) { return private_nodes.count(id) && converted.count(id); }))
        fail("Expected selected PRIVATE source products in the scoped graph.");
    const bool narrow_public_cxx = !public_cxx_standard.empty();
    using PublicLinks = std::map<std::string, std::map<std::string, std::size_t>>;
    PublicLinks public_links;
    for (const auto &[edge, site] : public_source_links)
        public_links[edge.first].emplace(edge.second, site);
    PublicLinks scoped_links;
    for (const auto &[dependency, provenance] : private_nodes)
        for (const auto &[owner, site] : provenance.owner_link_sites)
            scoped_links[owner].emplace(dependency, site);
    std::set<fs::path> named_modules;
    for (const auto &[id, node] : converted) {
        const auto &direct = direct_dependencies.at(id);
        const auto &proven = public_links[id];
        const auto &scoped = scoped_links[id];
        if (node.cxx != narrow_public_cxx || !named_modules.insert(portable_key(node.name)).second ||
            node.dependencies.size() != direct.size() || direct.size() != proven.size() + scoped.size() ||
            !std::all_of(direct.begin(), direct.end(),
                         [&](const auto &dep) { return proven.count(dep) + scoped.count(dep) == 1 && converted.count(dep); }))
            fail("--narrow-target-path requires distinct static targets of one language with only proven direct PUBLIC links: " +
                 node.name);
    }
    // analyze() has already rejected cycles. Cache the PUBLIC closure of
    // each direct dependency so every header root has a verified owner.
    std::map<std::string, std::set<std::string>> closures;
    std::function<const std::set<std::string> &(const std::string &)> closure;
    closure = [&](const std::string &id) -> const std::set<std::string> & {
        auto [entry, inserted] = closures.emplace(id, std::set<std::string>{id});
        if (inserted)
            for (const auto &[dependency, site] : public_links.at(id)) {
                const auto &members = closure(dependency);
                entry->second.insert(members.begin(), members.end());
            }
        return entry->second;
    };
    std::set<std::string> exposed;
    for (const auto &id : selected_ids) {
        const auto &members = closure(id);
        exposed.insert(members.begin(), members.end());
    }
    if (exposed.size() + private_nodes.size() != converted.size() ||
        std::any_of(private_nodes.begin(), private_nodes.end(),
                    [&](const auto &entry) { return exposed.count(entry.first) || !converted.count(entry.first); }))
        fail("--narrow-target-path requires every staged target to have a proven PUBLIC path.");
    // No raw cross-target search paths are emitted. SwiftPM supplies the
    // public header paths from the verified target dependency graph.
    for (auto &[id, node] : converted) {
        const auto reply_target = read_target(id);
        const auto groups = reply_target.value("compileGroups", Json::array());
        if (groups.size() != 1 || groups.at(0).value("language", "") != (narrow_public_cxx ? "CXX" : "C"))
            fail("--narrow-target-path requires one compile group of the selected language per PUBLIC source target.");
        if (narrow_public_cxx &&
            groups.at(0).value("languageStandard", Json::object()).value("standard", "") != public_cxx_standard)
            fail("--narrow-target-path requires explicit ISO C++" + public_cxx_standard +
                 (private_nodes.count(id) ? " in each scoped PRIVATE source target." : " in each PUBLIC source target."));
        const auto &own_headers = original_public_headers.at(id);
        const auto includes = groups.at(0).value("includes", Json::array());
        const auto proof = configured_proofs.find(id);
        const auto configured = proof == configured_proofs.end() ? std::map<fs::path, fs::path>{}
            : read_private_configured_includes(reply_target, root, build_root, proof->second);
        std::map<std::string, fs::path> retained_private_settings;
        std::set<fs::path> configured_inputs;
        for (const auto &[raw, mapped] : configured) {
            configured_inputs.insert(raw);
            const auto relative = mapped.lexically_relative(root);
            retained_private_settings.emplace(".headerSearchPath(" + swift(relative.generic_string()) + ")", relative);
        }
        std::map<fs::path, std::set<std::size_t>> inherited;
        for (const auto &[dependency, site] : public_links.at(id))
            for (const auto &owner : closure(dependency))
                inherited[original_public_headers.at(owner)].insert(site);
        for (const auto &[dependency, site] : scoped_links.at(id)) inherited[original_public_headers.at(dependency)].insert(site);
        const auto ordinary_path = [](const Json &include) -> fs::path {
            if (include.value("isSystem", false) || include.contains("languages")) return {};
            return include.at("path").get<std::string>();
        };
        const auto reject_include = [&name = node.name] {
            fail("--narrow-target-path requires PUBLIC includes from the proven direct CMake link: " + name);
        };
        if (includes.size() != inherited.size() + configured.size() + 1 || ordinary_path(includes.at(0)) != own_headers)
            reject_include();
        for (std::size_t i = 1; i < includes.size(); ++i) {
            const auto &include = includes.at(i);
            if (configured_inputs.erase(ordinary_path(include)) == 1) continue;
            const auto site = inherited.find(ordinary_path(include));
            if (site == inherited.end() || !include.contains("backtrace") ||
                !site->second.count(include.at("backtrace").get<std::size_t>()))
                reject_include();
            inherited.erase(site);
        }
        // Prior to assigning staged public roots, selected targets'
        // own includes used publicHeadersPath; internal roots were flags.
        auto owners = closure(id);
        for (const auto &[dependency, site] : scoped_links.at(id)) owners.insert(dependency);
        for (const auto &owner : owners) {
            if (owner == id && (selected_ids.count(id) || selected_private_products.count(id))) continue;
            const auto relative = original_public_headers.at(owner).lexically_relative(root);
            const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
            if (node.include_settings.erase(setting) != 1 ||
                std::count(node.settings.begin(), node.settings.end(), setting) != 1)
                fail("--narrow-target-path cannot replace a PUBLIC include setting: " + node.name);
            node.settings.erase(std::find(node.settings.begin(), node.settings.end(), setting));
        }
        if (!configured_inputs.empty() || node.include_settings != retained_private_settings)
            fail("--narrow-target-path found extra PUBLIC include settings: " + node.name);
        for (const auto &[setting, relative] : retained_private_settings)
            if (std::count(node.settings.begin(), node.settings.end(), setting) != 1)
                fail("Missing verified private configured include setting: " + node.name);
        const bool additional_flags = std::any_of(node.settings.begin(), node.settings.end(),
            [&](const auto &setting) { return !retained_private_settings.count(setting); });
        if (narrow_public_cxx && additional_flags)
            fail("--narrow-target-path cannot prove PUBLIC C++ definitions or flags reach Swift importers: " + node.name);
        if (!private_nodes.empty() && additional_flags)
            fail("Mixed PUBLIC/PRIVATE header staging does not support additional compiler flags or definitions: " + node.name);
        node.headers = own_headers;
    }
}

std::set<std::string> selected_private_source_products(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::set<std::string> &selected_ids) {
    std::set<std::string> public_incoming, private_incoming;
    for (const auto &[edge, site] : public_links) public_incoming.insert(edge.second);
    for (const auto &[edge, site] : private_links) private_incoming.insert(edge.second);
    std::set<std::string> products;
    auto roots = selected_ids;
    for (const auto &id : selected_ids) {
        const auto target = direct_dependencies.find(id);
        if (target == direct_dependencies.end())
            fail("Expected the selected PUBLIC root in the evaluated source graph.");
        if (!private_incoming.count(id)) continue;
        if (public_incoming.count(id))
            fail("A selected PRIVATE product cannot also be a PUBLIC dependency: " + id);
        products.insert(id);
        roots.erase(id);
    }
    // Preserve the existing exact edge validation and acyclic graph proof.
    const auto scoped = plan_scoped_private_header_nodes_for_roots(
        direct_dependencies, public_links, private_links, roots);
    for (const auto &id : products)
        if (!scoped.count(id))
            fail("A selected PRIVATE product must have a proven scoped owner: " + id);
    return products;
}

std::map<std::string, ScopedPrivateHeaderNode> plan_scoped_private_header_nodes(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::string &selected_id) {
    return plan_scoped_private_header_nodes_for_roots(direct_dependencies, public_links, private_links, {selected_id});
}

std::map<std::string, ScopedPrivateHeaderNode> plan_scoped_private_header_nodes_for_roots(
    const std::map<std::string, std::set<std::string>> &direct_dependencies,
    const SourceHeaderLinkSites &public_links, const SourceHeaderLinkSites &private_links,
    const std::set<std::string> &selected_ids) {
    if (selected_ids.empty() ||
        !std::all_of(selected_ids.begin(), selected_ids.end(),
                     [&](const auto &id) { return direct_dependencies.count(id) != 0; }))
        fail("Expected the selected PUBLIC root in the evaluated source graph.");
    std::size_t checked = 0;
    std::map<std::string, std::size_t> incoming;
    for (const auto &[owner, links] : direct_dependencies) incoming.emplace(owner, 0);
    for (const auto &[owner, links] : direct_dependencies)
        for (const auto &dep : links) {
            const auto edge = std::make_pair(owner, dep);
            if (!direct_dependencies.count(dep) || public_links.count(edge) + private_links.count(edge) != 1)
                fail("Source edge must have exactly one proven PUBLIC or PRIVATE link: " + owner + " -> " + dep);
            ++checked;
            ++incoming.at(dep);
        }
    if (checked != public_links.size() + private_links.size())
        fail("Found a PUBLIC or PRIVATE link not present in the evaluated source graph.");

    // Reject cycles even when the planner is invoked independently of conversion.
    Strings acyclic;
    for (const auto &[id, count] : incoming)
        if (count == 0) acyclic.push_back(id);
    std::size_t processed = 0;
    while (!acyclic.empty()) {
        const auto owner = std::move(acyclic.back());
        acyclic.pop_back();
        ++processed;
        for (const auto &dep : direct_dependencies.at(owner))
            if (--incoming.at(dep) == 0) acyclic.push_back(dep);
    }
    if (processed != direct_dependencies.size())
        fail("Cycle in the evaluated source header graph.");

    auto exposed = selected_ids;
    Strings pending(selected_ids.begin(), selected_ids.end());
    while (!pending.empty()) {
        const auto owner = std::move(pending.back());
        pending.pop_back();
        for (const auto &dep : direct_dependencies.at(owner))
            if (public_links.count({owner, dep}) && exposed.insert(dep).second) pending.push_back(dep);
    }
    std::map<std::string, ScopedPrivateHeaderNode> private_nodes;
    // Walk each PRIVATE path once, retaining the exact direct owner's link site.
    // A hidden target may only link PRIVATE dependencies: PUBLIC propagation
    // from a private implementation is intentionally outside this proof.
    pending.assign(exposed.begin(), exposed.end());
    while (!pending.empty()) {
        const auto owner = std::move(pending.back());
        pending.pop_back();
        for (const auto &dep : direct_dependencies.at(owner)) {
            const auto edge = std::make_pair(owner, dep);
            if (public_links.count(edge)) {
                if (!exposed.count(owner))
                    fail("A scoped PRIVATE source target cannot propagate a PUBLIC link: " + owner + " -> " + dep);
                continue;
            }
            if (exposed.count(dep))
                fail("A PRIVATE header dependency cannot also belong to the PUBLIC graph: " + dep);
            auto [node, inserted] = private_nodes.try_emplace(dep);
            if (!node->second.owner_link_sites.emplace(owner, private_links.at(edge)).second)
                fail("A PRIVATE header dependency must have an unambiguous direct link from each owner: " + dep);
            if (inserted) pending.push_back(dep);
        }
    }
    if (direct_dependencies.size() != exposed.size() + private_nodes.size())
        fail("The source graph contains targets outside the PUBLIC graph and its scoped PRIVATE dependencies.");
    return private_nodes;
}

} // namespace cmake2spm
