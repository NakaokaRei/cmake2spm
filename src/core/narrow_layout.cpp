#include "narrow_layout.hpp"
#include "files.hpp"
#include "target_path.hpp"

#include <algorithm>
#include <utility>

namespace cmake2spm {

std::set<std::string> infer_private_hidden_targets(
    const std::map<std::string, Target> &converted, const std::set<std::string> &roots,
    std::map<std::string, std::set<std::string>> &private_links,
    const std::map<std::string, std::set<std::string>> &direct_dependencies) {
    // The graph analyzer already rejects cycles and evaluates one target per ID.
    // Generic CMake build dependencies can include the transitive link closure.
    std::set<std::string> hidden;
    auto reachable = roots;
    for (const auto &id : roots) {
        const auto &published = converted.at(id);
        reachable.insert(published.reachable.begin(), published.reachable.end());
    }
    const bool proven = reachable.size() == converted.size() &&
        std::all_of(converted.begin(), converted.end(), [&](const auto &entry) {
            const auto &[id, target] = entry;
            const auto &links = private_links[id];
            return reachable.count(id) != 0 && direct_dependencies.at(id) == links &&
                target.dependencies.size() == links.size() &&
                std::all_of(links.begin(), links.end(), [&](const auto &dependency) {
                    return converted.count(dependency) != 0;
                });
        });
    if (proven)
        for (const auto &id : reachable)
            if (roots.count(id) == 0) hidden.insert(id);
    return hidden;
}

void apply_narrow_target_layout(const fs::path &root, std::map<std::string, Target> &converted,
                                const NarrowLayoutGraph &graph, NarrowLayoutPlan &plan,
                                PortablePathKey portable_key) {
    const bool narrow_hidden_graph = graph.hidden_graph;
    const bool narrow_public_graph = graph.public_graph;
    const auto &narrow_hidden_targets = graph.hidden_targets;
    auto &narrow_private_links = graph.private_links;
    const auto &direct_dependencies = graph.direct_dependencies;
    const auto &private_nodes = graph.private_nodes;
    const auto &private_headers = graph.private_headers;
    const auto &narrow_public_header_roots = graph.public_header_roots;
    auto &narrow_header_parents = plan.header_parents;
    auto &narrow_module_maps = plan.module_maps;
    auto &private_parents = plan.private_parents;
    auto &private_copies = plan.private_copies;
    for (auto &[id, target] : converted) {
        if (target.dynamic || target.executable || !target.object_artifacts.empty() ||
            (!target.dependencies.empty() && !narrow_hidden_graph && !narrow_public_graph &&
             (!graph.multiple_products || narrow_private_links[id] != direct_dependencies.at(id) ||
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
}

void plan_private_product_facades(const fs::path &root, const fs::path &private_product_directory,
    std::map<std::string, Target> &converted, const std::set<std::string> &selected_private_products,
    const TargetHeaderFiles &private_headers, TargetHeaderFiles &staged_public_headers,
    std::set<std::string> &public_roots, Strings &product_ids,
    std::map<fs::path, std::string> &narrow_module_maps,
    std::map<std::string, std::string> &private_product_facades, PortablePathKey portable_key) {
    // This directory is independent of every original CMake target path.
    // Reject case-insensitive collisions before changing the manifest graph.
    for (const auto &entry : fs::directory_iterator(root))
        if (portable_key(entry.path().filename()) == portable_key(private_product_directory.filename()))
            fail("Private product facade directory already exists.");
    std::set<fs::path> module_names;
    for (const auto &[id, target] : converted) module_names.insert(portable_key(target.name));
    for (const auto &id : selected_private_products) {
        auto &implementation = converted.at(id);
        const auto name = implementation.name;
        const auto internal_name = name + "_cmake2spm_impl";
        if (!module_names.insert(portable_key(internal_name)).second)
            fail("Private implementation module name collides with a converted CMake target: " + internal_name);
        // Preserve the already translated native math link on the single
        // implementation target. The facade must not duplicate linker settings.
        const Strings native_math{ ".linkedLibrary(\"m\")" };
        const Strings linux_math{ ".linkedLibrary(\"m\", .when(platforms: [.linux]))" };
        if (!implementation.libraries.empty() &&
            (!implementation.cxx || (implementation.libraries != native_math && implementation.libraries != linux_math)))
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
        facade.cxx = implementation.cxx;
        facade.sources = {swift(facade.cxx ? "shim.cpp" : "shim.c")};
        facade.dependencies = {swift(internal_name)};
        converted.emplace(facade_id, std::move(facade));
        staged_public_headers.emplace(facade_id, private_headers.at(id));
        public_roots.insert(facade_id);
        for (auto &product : product_ids)
            if (product == id) product = facade_id;
        private_product_facades.emplace(id, facade_id);
    }
}

} // namespace cmake2spm
