#include "target_selection.hpp"
#include "files.hpp"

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
    const fs::path &cmake_root, const fs::path &build_root) {
    try {
        const auto selected = select_targets(options, configuration, reply, cmake_root, build_root);
        const auto roots = options.multiple_products ? selected.selected_products : std::set<std::string>{selected.selected_id};
        std::set<std::string> generated;
        ConfiguredHeaderPlan result;
        for (const auto &id : roots) {
            const auto target = read_reply(reply_file(reply, selected.entries.at(id)));
            if (target.at("type") != "STATIC_LIBRARY" || populated(target, "dependencies") ||
                populated(target, "orderDependencies") || populated(target, "linkLibraries") ||
                populated(target, "interfaceLinkLibraries") || populated(target, "compileDependencies") ||
                populated(target, "interfaceCompileDependencies") || populated(target, "objectDependencies"))
                return std::nullopt;
            bool has_generated = false;
            for (const auto &source : target.at("sources")) {
                const auto file = fs::weakly_canonical(cmake_root / source.at("path").get<std::string>());
                if (source.value("isGenerated", false) || within(build_root, file)) has_generated = true;
            }
            if (!has_generated) {
                // Do not make another product's configured headers reachable
                // through an unproven build include of this product.
                for (const auto &group : target.value("compileGroups", Json::array()))
                    for (const auto &include : group.value("includes", Json::array()))
                        if (within(build_root, fs::weakly_canonical(include.at("path").get<std::string>())))
                            return std::nullopt;
                continue;
            }
            for (const auto &path : infer_configured_headers(target, root, cmake_root, build_root)) {
                generated.insert(path);
                result.by_target[id].insert(build_root / path);
            }
        }
        if (generated.empty()) return std::nullopt;
        result.generated.assign(generated.begin(), generated.end());
        return result;
    } catch (const std::exception &) {
        // This preflight neither stages inputs nor changes the graph. Leave
        // unsupported/ambiguous metadata to the existing conversion checks.
        return std::nullopt;
    }
}

} // namespace cmake2spm
