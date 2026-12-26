#include "public_headers.hpp"

#include "files.hpp"

#include <algorithm>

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
    const std::set<std::string> &selected_private_products) {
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
        if (includes.size() != inherited.size() + 1 || ordinary_path(includes.at(0)) != own_headers)
            reject_include();
        for (std::size_t i = 1; i < includes.size(); ++i) {
            const auto &include = includes.at(i);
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
        if (!node.include_settings.empty())
            fail("--narrow-target-path found extra PUBLIC include settings: " + node.name);
        if (narrow_public_cxx && !node.settings.empty())
            fail("--narrow-target-path cannot prove PUBLIC C++ definitions or flags reach Swift importers: " + node.name);
        if (!private_nodes.empty() && !node.settings.empty())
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
