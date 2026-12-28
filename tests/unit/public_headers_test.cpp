#include "public_headers.hpp"
#include "fetched_public_headers.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>

namespace {

using namespace cmake2spm;

void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}

fs::path normalize(const fs::path &path) {
    return path.lexically_normal();
}

Json include_at(const fs::path &path, std::size_t site) {
    return {{"path", path.generic_string()}, {"backtrace", site}};
}

void test_private_plan(const std::string &mode) {
    std::map<std::string, std::set<std::string>> graph{
        {"Root", {"Mid"}}, {"Mid", {"Detail"}}, {"Detail", {}}
    };
    SourceHeaderLinkSites outward{{{"Root", "Mid"}, 3}};
    SourceHeaderLinkSites inward{{{"Mid", "Detail"}, 7}};
    std::map<std::string, std::size_t> expected{{"Mid", 7}};
    if (mode == "plan_shared_private_leaf") {
        graph.at("Root").insert("Detail");
        inward.emplace(std::make_pair("Root", "Detail"), 11);
        expected.emplace("Root", 11);
    }
    if (mode == "plan_nested_private_graph") {
        graph.at("Detail").insert("Nested");
        graph.emplace("Nested", std::set<std::string>{"Shared"});
        graph.at("Mid").insert("Shared");
        graph.emplace("Shared", std::set<std::string>{});
        inward.emplace(std::make_pair("Detail", "Nested"), 13);
        inward.emplace(std::make_pair("Nested", "Shared"), 17);
        inward.emplace(std::make_pair("Mid", "Shared"), 19);
        const auto result = plan_scoped_private_header_nodes(graph, outward, inward, "Root");
        require(result.size() == 3 && result.at("Detail").owner_link_sites == expected &&
                result.at("Nested").owner_link_sites == std::map<std::string, std::size_t>{{"Detail", 13}} &&
                result.at("Shared").owner_link_sites == std::map<std::string, std::size_t>{{"Mid", 19}, {"Nested", 17}},
                "Expected each hidden node exactly once with direct owner provenance at every depth");
        return;
    }
    std::string diagnostic;
    if (mode == "reject_public_private_leaf") {
            graph.at("Root").insert("Detail");
            outward.emplace(std::make_pair("Root", "Detail"), 11);
            diagnostic = "cannot also belong to the PUBLIC graph";
    } else if (mode == "reject_hidden_public_link") {
        graph.at("Detail").insert("Nested");
        graph.emplace("Nested", std::set<std::string>{});
        outward.emplace(std::make_pair("Detail", "Nested"), 13);
        diagnostic = "cannot propagate a PUBLIC link";
    } else if (mode == "reject_private_cycle") {
        graph.at("Detail").insert("Nested");
        graph.emplace("Nested", std::set<std::string>{"Detail"});
        inward.emplace(std::make_pair("Detail", "Nested"), 13);
        inward.emplace(std::make_pair("Nested", "Detail"), 17);
        diagnostic = "Cycle in the evaluated source header graph";
    } else if (mode == "reject_unreachable_private_graph") {
        graph.emplace("Detached", std::set<std::string>{"Nested"});
        graph.emplace("Nested", std::set<std::string>{});
        inward.emplace(std::make_pair("Detached", "Nested"), 13);
        diagnostic = "outside the PUBLIC graph and its scoped PRIVATE dependencies";
    }
    if (!diagnostic.empty()) {
        try {
            (void)plan_scoped_private_header_nodes(graph, outward, inward, "Root");
        } catch (const std::exception &error) {
            require(std::string(error.what()).find(diagnostic) != std::string::npos, error.what());
            return;
        }
        throw std::runtime_error("Expected unsupported private source graph to be rejected");
    }
    const auto result = plan_scoped_private_header_nodes(graph, outward, inward, "Root");
    require(result.size() == 1 && result.at("Detail").owner_link_sites == expected,
            "Expected exactly one scoped private leaf with its exact direct link site per owner");
}

void test_deep_private_plan() {
    constexpr std::size_t depth = 512;
    std::map<std::string, std::set<std::string>> graph{{"Root", {"Public"}}, {"Public", {"Node0"}}};
    SourceHeaderLinkSites public_links{{{"Root", "Public"}, 1}};
    SourceHeaderLinkSites private_links{{{"Public", "Node0"}, 2}};
    for (std::size_t i = 0; i < depth; ++i) {
        const auto node = "Node" + std::to_string(i);
        graph.try_emplace(node);
        if (i + 1 < depth) {
            const auto dependency = "Node" + std::to_string(i + 1);
            graph.at(node).insert(dependency);
            private_links.emplace(std::make_pair(node, dependency), i + 3);
        }
    }
    // The final dependency also has a public-facing implementation owner;
    // it still has to remain one hidden node with both direct link sites.
    const auto last = "Node" + std::to_string(depth - 1);
    graph.at("Public").insert(last);
    private_links.emplace(std::make_pair("Public", last), depth + 3);
    const auto plan = plan_scoped_private_header_nodes(graph, public_links, private_links, "Root");
    require(plan.size() == depth, "Expected every nested PRIVATE dependency exactly once");
    require(plan.at("Node0").owner_link_sites == std::map<std::string, std::size_t>{{"Public", 2}},
            "Expected exact first owner");
    require(plan.at(last).owner_link_sites ==
                std::map<std::string, std::size_t>{{"Node" + std::to_string(depth - 2), depth + 1},
                                                  {"Public", depth + 3}},
            "Expected the shared deepest dependency and both proven link sites");
}

void test_shared_private_validation(bool wrong_site) {
    const fs::path root = fs::absolute("shared-private-header-fixture");
    const std::map<std::string, fs::path> headers{
        {"Root", root / "root/include"}, {"Left", root / "left/include"},
        {"Right", root / "right/include"}, {"Detail", root / "detail/include"}
    };
    const std::map<std::string, std::set<std::string>> graph{
        {"Root", {"Left", "Right"}}, {"Left", {"Detail"}},
        {"Right", {"Detail"}}, {"Detail", {}}
    };
    const SourceHeaderLinkSites public_links{{{"Root", "Left"}, 3}, {{"Root", "Right"}, 4}};
    const SourceHeaderLinkSites private_links{{{"Left", "Detail"}, 7}, {{"Right", "Detail"}, 11}};
    const auto plan = plan_scoped_private_header_nodes(graph, public_links, private_links, "Root");

    std::map<std::string, Target> targets;
    for (const auto &[id, path] : headers) {
        auto &target = targets[id];
        target.name = id;
        target.headers = "placeholder";
        for (const auto &dependency : graph.at(id)) target.dependencies.push_back(dependency);
    }
    const auto add_search_path = [&](const std::string &target, const std::string &owner) {
        auto &item = targets.at(target);
        const auto relative = headers.at(owner).lexically_relative(root);
        const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
        item.include_settings.emplace(setting, relative);
        item.settings.push_back(setting);
    };
    for (const auto &id : {"Left", "Right", "Detail"}) add_search_path(id, id);
    add_search_path("Root", "Left");
    add_search_path("Root", "Right");
    add_search_path("Left", "Detail");
    add_search_path("Right", "Detail");
    const auto read_target = [&](const std::string &id) {
        auto includes = Json::array({include_at(headers.at(id), 1)});
        if (id == "Root") {
            includes.push_back(include_at(headers.at("Left"), 3));
            includes.push_back(include_at(headers.at("Right"), 4));
        } else if (id == "Left") {
            includes.push_back(include_at(headers.at("Detail"), 7));
        } else if (id == "Right") {
            includes.push_back(include_at(headers.at("Detail"), wrong_site ? 7 : 11));
        }
        return Json{{"compileGroups", Json::array({{{"language", "C"}, {"includes", includes}}})}};
    };
    try {
        validate_narrow_public_header_graph(targets, graph, public_links, headers, "Root", "", root,
                                            read_target, normalize, plan);
    } catch (const std::exception &error) {
        require(wrong_site && std::string(error.what()).find(
                    "PUBLIC includes from the proven direct CMake link: Right") != std::string::npos,
                error.what());
        return;
    }
    require(!wrong_site, "Expected another owner's PRIVATE link site to be rejected");
    for (const auto &[id, target] : targets)
        require(target.include_settings.empty() && target.settings.empty() && target.headers == headers.at(id),
                "Expected per-owner validated header settings");
}

void test_nested_private_validation(bool transitive_include) {
    const fs::path root = fs::absolute("nested-private-header-fixture");
    const std::map<std::string, fs::path> headers{
        {"Root", root / "root/include"}, {"Mid", root / "mid/include"},
        {"Detail", root / "detail/include"}, {"Nested", root / "nested/include"}
    };
    const std::map<std::string, std::set<std::string>> graph{
        {"Root", {"Mid"}}, {"Mid", {"Detail"}}, {"Detail", {"Nested"}}, {"Nested", {}}
    };
    const SourceHeaderLinkSites public_links{{{"Root", "Mid"}, 3}};
    const SourceHeaderLinkSites private_links{{{"Mid", "Detail"}, 7}, {{"Detail", "Nested"}, 11}};
    const auto plan = plan_scoped_private_header_nodes(graph, public_links, private_links, "Root");
    std::map<std::string, Target> targets;
    for (const auto &[id, path] : headers) {
        auto &target = targets[id];
        target.name = id;
        target.headers = "placeholder";
        for (const auto &dependency : graph.at(id)) target.dependencies.push_back(dependency);
    }
    const auto add_search_path = [&](const std::string &target, const std::string &owner) {
        auto &item = targets.at(target);
        const auto relative = headers.at(owner).lexically_relative(root);
        const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
        item.include_settings.emplace(setting, relative);
        item.settings.push_back(setting);
    };
    for (const auto &id : {"Mid", "Detail", "Nested"}) add_search_path(id, id);
    add_search_path("Root", "Mid");
    add_search_path("Mid", "Detail");
    add_search_path("Detail", "Nested");
    if (transitive_include) add_search_path("Mid", "Nested");
    const auto read_target = [&](const std::string &id) {
        auto includes = Json::array({include_at(headers.at(id), 1)});
        if (id == "Root") includes.push_back(include_at(headers.at("Mid"), 3));
        if (id == "Mid") {
            includes.push_back(include_at(headers.at("Detail"), 7));
            if (transitive_include) includes.push_back(include_at(headers.at("Nested"), 7));
        }
        if (id == "Detail") includes.push_back(include_at(headers.at("Nested"), 11));
        return Json{{"compileGroups", Json::array({{{"language", "C"}, {"includes", includes}}})}};
    };
    try {
        validate_narrow_public_header_graph(targets, graph, public_links, headers, "Root", "", root,
                                            read_target, normalize, plan);
    } catch (const std::exception &error) {
        require(transitive_include && std::string(error.what()).find(
                    "PUBLIC includes from the proven direct CMake link: Mid") != std::string::npos,
                error.what());
        return;
    }
    require(!transitive_include, "Expected transitive PRIVATE header leakage to be rejected");
    for (const auto &[id, target] : targets)
        require(target.include_settings.empty() && target.settings.empty() && target.headers == headers.at(id),
                "Expected validation to remove only the exact per-owner include settings");
}

void test_multiple_public_roots(const std::string &mode) {
    std::map<std::string, std::set<std::string>> graph{
        {"RootA", {"Shared"}}, {"RootB", {"Shared"}}, {"Shared", {"Hidden"}}, {"Hidden", {}}
    };
    SourceHeaderLinkSites outward{{{"RootA", "Shared"}, 3}, {{"RootB", "Shared"}, 5}};
    SourceHeaderLinkSites inward{{{"Shared", "Hidden"}, 7}};
    std::set<std::string> roots{"RootA", "RootB"};
    if (mode == "reject_private_selected_product") roots.insert("Hidden");
    std::set<std::string> private_leaves;
    if (mode == "validate_separate_private_product") {
        roots.insert("Hidden");
        private_leaves = selected_private_source_products(graph, outward, inward, roots);
        require(private_leaves == std::set<std::string>{"Hidden"}, "Expected selected implementation leaf");
        roots.erase("Hidden");
    }
    if (mode == "reject_missing_public_root") roots.insert("Missing");
    const std::string diagnostic = mode == "reject_private_selected_product"
        ? "cannot also belong to the PUBLIC graph" : mode == "reject_missing_public_root"
        ? "Expected the selected PUBLIC root" : "";
    std::map<std::string, ScopedPrivateHeaderNode> plan;
    try {
        plan = plan_scoped_private_header_nodes_for_roots(graph, outward, inward, roots);
    } catch (const std::exception &error) {
        require(!diagnostic.empty() && std::string(error.what()).find(diagnostic) != std::string::npos,
                error.what());
        return;
    }
    require(diagnostic.empty(), "Expected unsupported product roots to be rejected");
    require(plan.size() == 1 &&
            plan.at("Hidden").owner_link_sites == std::map<std::string, std::size_t>{{"Shared", 7}},
            "Shared PUBLIC dependency must have exactly one scoped private owner");
    const fs::path root = fs::absolute("multi-public-header-fixture");
    const std::map<std::string, fs::path> headers{
        {"RootA", root / "roota/include"}, {"RootB", root / "rootb/include"},
        {"Shared", root / "shared/include"}, {"Hidden", root / "hidden/include"}
    };
    std::map<std::string, Target> targets;
    for (const auto &[id, links] : graph) {
        auto &node = targets[id];
        node.name = id;
        node.headers = "placeholder";
        node.dependencies.assign(links.begin(), links.end());
    }
    const auto add_search_path = [&](const std::string &target, const std::string &owner) {
        auto &node = targets.at(target);
        const auto relative = headers.at(owner).lexically_relative(root);
        const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
        node.include_settings.emplace(setting, relative);
        node.settings.push_back(setting);
    };
    add_search_path("RootA", "Shared");
    add_search_path("RootB", "Shared");
    add_search_path("Shared", "Shared");
    add_search_path("Shared", "Hidden");
    if (private_leaves.empty()) add_search_path("Hidden", "Hidden");
    const auto read_target = [&](const std::string &name) {
        auto includes = Json::array({include_at(headers.at(name), 1)});
        if (name == "RootA") includes.push_back(include_at(headers.at("Shared"), 3));
        if (name == "RootB") {
            const std::size_t site = mode == "reject_second_public_root_site" ? 3 : 5;
            includes.push_back(include_at(headers.at("Shared"), site));
        }
        if (name == "Shared") includes.push_back(include_at(headers.at("Hidden"), 7));
        return Json{{"compileGroups", Json::array({Json{{"language", "C"}, {"includes", includes}}})}};
    };
    try {
        validate_narrow_public_header_graph_for_roots(
            targets, graph, outward, headers, roots, "", root, read_target, normalize, plan, private_leaves);
    } catch (const std::exception &error) {
        require(mode == "reject_second_public_root_site" &&
                std::string(error.what()).find("PUBLIC includes from the proven direct CMake link: RootB") != std::string::npos,
                error.what());
        return;
    }
    require(mode != "reject_second_public_root_site", "Expected incorrect provenance on the second root to fail");
    for (const auto &[id, node] : targets)
        require(node.headers == headers.at(id) && node.include_settings.empty() && node.settings.empty(),
                "Expected one header root for every proven target and no raw cross-target include settings");
}

void test_separate_private_products(const std::string &mode) {
    std::map<std::string, std::set<std::string>> graph{
        {"RootA", {"Shared"}}, {"RootB", {"Shared"}}, {"Shared", {"Hidden", "Detail"}},
        {"Hidden", {}}, {"Detail", {}}
    };
    SourceHeaderLinkSites outward{{{"RootA", "Shared"}, 3}, {{"RootB", "Shared"}, 5}};
    SourceHeaderLinkSites inward{{{"Shared", "Hidden"}, 7}, {{"Shared", "Detail"}, 11}};
    std::set<std::string> selected{"RootA", "RootB", "Shared", "Hidden", "Detail"};
    std::string expected;
    if (mode == "reject_private_product_public_incoming") {
        graph.at("RootA").insert("Hidden");
        outward.emplace(std::make_pair("RootA", "Hidden"), 13);
        expected = "cannot also be a PUBLIC dependency";
    } else if (mode == "plan_private_nonleaf_products") {
        graph.at("Hidden").insert("Detail");
        inward.emplace(std::make_pair("Hidden", "Detail"), 13);
    } else if (mode == "reject_private_product_public_outgoing") {
        graph.at("Hidden").insert("Detail");
        outward.emplace(std::make_pair("Hidden", "Detail"), 13);
        inward.erase({"Shared", "Detail"});
        graph.at("Shared").erase("Detail");
        selected.erase("Detail");
        expected = "cannot propagate a PUBLIC link";
    } else if (mode == "reject_private_product_unproven_edge") {
        inward.erase({"Shared", "Hidden"});
        expected = "Source edge must have exactly one proven PUBLIC or PRIVATE link";
    }
    try {
        const auto leaves = selected_private_source_products(graph, outward, inward, selected);
        require(expected.empty(), "Expected separate PRIVATE selection to fail");
        require(leaves == std::set<std::string>{"Detail", "Hidden"},
                "Expected both independently selected PRIVATE targets, not their PUBLIC owners");
        if (mode == "plan_private_nonleaf_products") {
            require(selected_private_source_products(graph, outward, inward, {"RootA", "RootB", "Hidden"}) ==
                    std::set<std::string>{"Hidden"}, "Unselected nested implementation must remain private");
        }
        require(selected_private_source_products(graph, outward, inward, {"RootA", "RootB"}).empty(),
                "Unselected private dependencies must not become public products");
    } catch (const std::exception &error) {
        require(!expected.empty() && std::string(error.what()).find(expected) != std::string::npos,
                error.what());
        return;
    }
}

void test_inferred_public_source_graph(const std::string &mode) {
    const auto make_target = [] {
        return Json{{"type", "STATIC_LIBRARY"},
                    {"backtraceGraph", {{"commands", Json::array({"target_link_libraries"})},
                                         {"nodes", Json::array({Json{{"command", 0}}})}}}};
    };
    std::map<std::string, Json> graph{{"Root", make_target()}, {"Mid", make_target()}, {"Detail", make_target()}};
    const Json outward{{"id", "Mid"}, {"backtrace", 0}};
    const Json inward{{"id", "Detail"}, {"backtrace", 0}};
    auto &root = graph.at("Root");
    root["linkLibraries"] = Json::array({outward});
    root["compileDependencies"] = Json::array({outward});
    root["interfaceCompileDependencies"] = Json::array({outward});
    root["interfaceLinkLibraries"] = Json::array({outward});
    graph.at("Mid")["linkLibraries"] = Json::array({inward});
    graph.at("Mid")["compileDependencies"] = Json::array({inward});
    if (mode == "infer_private_only" || mode == "infer_public_below_private_root")
        root.erase("interfaceCompileDependencies");
    if (mode == "infer_public_below_private_root") {
        graph.at("Mid")["interfaceLinkLibraries"] = Json::array({inward});
        graph.at("Mid")["interfaceCompileDependencies"] = Json::array({inward});
    }
    if (mode == "infer_no_proven_public") root["interfaceCompileDependencies"][0]["fromDependency"] = "Other";
    if (mode == "infer_imported_source_graph") graph.at("Detail")["imported"] = true;
    if (mode == "infer_shared_source_graph") graph.at("Mid")["type"] = "SHARED_LIBRARY";
    if (mode == "infer_duplicate_public_site") root["interfaceCompileDependencies"].push_back(outward);
    if (mode == "infer_nonlocal_source_graph") graph.erase("Detail");
    const auto actual = has_proven_public_link_in_static_source_graph({"Root"}, [&](const std::string &id) -> std::optional<Json> {
        const auto found = graph.find(id);
        if (found == graph.end()) return std::nullopt;
        return found->second;
    });
    require(actual == (mode == "infer_proven_public_graph"), "Unexpected source-layout inference for " + mode);
}

void test_default_public_layout(const std::string &mode) {
    TempDirectory source, build;
    const auto root = fs::canonical(source.path);
    const bool cxx = mode == "default_cxx_native_math" || mode == "default_public_only_cpp" || mode == "default_private_only_cpp";
    std::map<std::string, Json> graph;
    std::set<std::string> roots{"Root", "Detail"};
    if (mode == "default_automatic" || mode == "default_private_only_automatic") roots.insert("Mid");
    if (mode == "default_single_selected" || mode == "default_private_only_unselected") roots.erase("Detail");
    for (const std::string name : {"Root", "Mid", "Detail"}) {
        const auto folder = root / name;
        fs::create_directories(folder / "include");
        fs::create_directories(folder / "src");
        create_file(folder / "include" / (name + ".h"), "int answer(void);\n");
        const auto source_file = folder / "src" / (name + (cxx ? ".cpp" : ".c"));
        create_file(source_file, "int answer(void) { return 42; }\n");
        const auto include = include_at(folder / "include", 1);
        Json group{{"language", cxx ? "CXX" : "C"}, {"includes", Json::array({include})}};
        if (cxx) {
            group["languageStandard"] = {{"standard", "20"}};
            group["compileCommandFragments"] = Json::array({Json{{"fragment", "-std=c++20"}}});
        }
        graph.emplace(name, Json{
            {"name", name}, {"type", "STATIC_LIBRARY"},
            {"backtraceGraph", {{"commands", Json::array({"target_link_libraries", "target_include_directories"})},
                                {"nodes", Json::array({Json{{"command", 0}}, Json{{"command", 1}}})}}},
            {"interfaceIncludes", Json::array({include})},
            {"compileGroups", Json::array({group})},
            {"sources", Json::array({Json{{"path", source_file.lexically_relative(root).generic_string()},
                                           {"compileGroupIndex", 0}}})}
        });
    }
    const auto link = [&](const std::string &owner, const std::string &dependency, bool outward) {
        const Json edge{{"id", dependency}, {"backtrace", 0}};
        auto &caller = graph.at(owner);
        caller["linkLibraries"].push_back(edge);
        caller["compileDependencies"].push_back(edge);
        caller["interfaceLinkLibraries"].push_back(edge);
        if (outward) caller["interfaceCompileDependencies"].push_back(edge);
        caller["compileGroups"][0]["includes"].push_back(include_at(root / dependency / "include", 0));
        caller["dependencies"].push_back(Json{{"id", dependency}});
    };
    link("Root", "Mid", true);
    const bool public_only = mode == "default_public_only_c" || mode == "default_public_only_cpp";
    link("Mid", "Detail", public_only);
    if (public_only) {
        roots.insert("Mid");
        graph.at("Root")["compileGroups"][0]["includes"].push_back(include_at(root / "Detail/include", 0));
    }
    graph.at("Root")["dependencies"].push_back(Json{{"id", "Detail"}});
    if (cxx) graph.at("Detail")["linkLibraries"].push_back(Json{{"fragment", "m"}, {"backtrace", 0}});
    if (mode == "default_extra_include") {
        fs::create_directories(root / "other");
        graph.at("Root")["compileGroups"][0]["includes"].push_back(include_at(root / "other", 1));
    }
    if (mode == "default_compile_definition")
        graph.at("Mid")["compileGroups"][0]["defines"] = Json::array({Json{{"define", "EXTRA=1"}}});
    if (mode == "default_reserved_directory") fs::create_directories(root / "Mid/SwiftPMHeaders");
    if (mode == "default_unproven_edge") graph.at("Mid").erase("interfaceLinkLibraries");
    if (mode == "default_hidden_public") graph.at("Mid")["interfaceCompileDependencies"] = graph.at("Mid")["compileDependencies"];
    if (mode.rfind("default_private_only", 0) == 0 || mode == "default_public_below_private_root")
        graph.at("Root").erase("interfaceCompileDependencies");
    if (mode == "default_public_below_private_root")
        graph.at("Mid")["interfaceCompileDependencies"] = graph.at("Mid")["compileDependencies"];
    if (mode == "default_no_links") {
        graph.at("Root").erase("linkLibraries");
        graph.at("Root").erase("compileDependencies");
        graph.at("Root").erase("interfaceLinkLibraries");
        graph.at("Root").erase("interfaceCompileDependencies");
        graph.at("Root").erase("dependencies");
        graph.at("Root")["compileGroups"][0]["includes"].erase(1);
        roots = {"Root"};
    }
    if (mode == "default_extra_dependency") graph.at("Mid")["dependencies"].push_back(Json{{"id", "Utility"}});
    if (mode == "default_generated_source") graph.at("Detail")["sources"][0]["isGenerated"] = true;
    if (mode == "default_duplicate_header")
        create_file(root / "Root/include/Detail.h", "int other(void);\n");
    const auto actual = infer_scoped_source_layout(roots, root, build.path,
        [&](const std::string &id) -> std::optional<Json> {
            const auto found = graph.find(id);
            return found == graph.end() ? std::nullopt : std::optional<Json>(found->second);
        }, normalize);
    const bool public_case = mode == "default_selected" || mode == "default_automatic" ||
                       mode == "default_cxx_native_math" || mode == "default_single_selected" ||
                       mode == "default_public_only_c" || mode == "default_public_only_cpp";
    const auto expected = public_case ? ScopedSourceLayout::public_dependencies
        : mode.rfind("default_private_only", 0) == 0 ? ScopedSourceLayout::private_dependencies
                                         : ScopedSourceLayout::none;
    require(actual == expected, "Unexpected default layout selection for " + mode);
    require(!fs::exists(root / "Package.swift"), "Default layout preflight must not write a package");
}

void test_fetched_public_c_link(const std::string &mode) {
    const TempDirectory tmp;
    const auto consumer_headers = tmp.path / "root/include";
    const auto producer_headers = tmp.path / "leaf/include";
    fs::create_directories(consumer_headers);
    fs::create_directories(producer_headers);
    create_file(consumer_headers / "root.h", "#pragma once\n");
    create_file(producer_headers / "leaf.h", "#pragma once\n");
    const Json link = {{"id", "Leaf"}, {"backtrace", 0}};
    Json producer = {{"name", "Leaf"}, {"type", "STATIC_LIBRARY"},
        {"compileGroups", Json::array({Json{{"language", "C"}}})}};
    Json consumer = {{"name", "Root"}, {"type", "STATIC_LIBRARY"},
        {"backtraceGraph", {{"commands", Json::array({"target_link_libraries"})},
                            {"nodes", Json::array({Json{{"command", 0}}})}}},
        {"linkLibraries", Json::array({link})},
        {"compileDependencies", Json::array({link})},
        {"interfaceCompileDependencies", Json::array({link})},
        {"interfaceLinkLibraries", Json::array({link})},
        {"compileGroups", Json::array({Json{{"language", "C"}, {"includes",
            Json::array({include_at(consumer_headers, 2), include_at(producer_headers, 0)})}}})}};
    if (mode == "fetched_public_c_wrong_site")
        consumer["compileGroups"][0]["includes"][1]["backtrace"] = 1;
    else if (mode == "fetched_public_c_private_edge")
        consumer.erase("interfaceCompileDependencies");
    else if (mode == "fetched_public_c_transitive_public")
        producer["interfaceCompileDependencies"] = Json::array({Json{{"id","Other"}}});
    else if (mode == "fetched_public_c_export_definition")
        producer["interfaceDefines"] = Json::array({Json{{"define","MODE=1"}}});
    else if (mode == "fetched_public_c_inherited_definition")
        consumer["compileGroups"][0]["defines"] = Json::array({Json{{"define","MODE=1"}}});
    else if (mode == "fetched_public_c_compile_option")
        producer["compileGroups"][0]["compileCommandFragments"] = Json::array({Json{{"fragment","-Wall"}}});
    else if (mode == "fetched_public_c_cpp")
        producer["compileGroups"][0]["language"] = "CXX";
    else if (mode == "fetched_public_c_duplicate_header")
        create_file(producer_headers / "ROOT.h", "#pragma once\n");
    else if (mode == "fetched_public_c_extra_link")
        consumer["linkLibraries"].push_back(Json{{"id", "Other"}, {"backtrace", 0}});
    const bool proven = proven_fetched_graph_public_source_links("Root", {"Root", "Leaf"},
        [&](const std::string &id) { return id == "Root" ? consumer : producer; },
        [&](const Json &node) { return node.at("name") == "Root" ? consumer_headers : producer_headers; });
    require(proven == (mode == "fetched_public_c_proven"), "Unexpected local PUBLIC C proof result: " + mode);
}

void test_fetched_public_c_graph(const std::string &mode) {
    const TempDirectory tmp;
    const auto canonical_root = fs::canonical(tmp.path);
    std::map<std::string, Json> targets;
    std::map<std::string, fs::path> roots;
    std::set<std::string> published;
    const auto construct = [&](const std::string &name, const Strings &direct) {
        published.insert(name);
        const auto header = canonical_root / name / "include";
        fs::create_directories(header);
        create_file(header / (name + ".h"), "#pragma once\n");
        roots[name] = header;
        auto &target = targets[name];
        target = {{"name",name}, {"type","STATIC_LIBRARY"},
            {"backtraceGraph", {{"commands", Json::array({"target_link_libraries"})},
                                {"nodes", Json::array({Json{{"command",0}}, Json{{"command",0}}})}}},
            {"compileGroups", Json::array({Json{{"language","C"},
                {"includes", Json::array({include_at(header, 2)})}}})}};
        for (std::size_t i = 0; i < direct.size(); ++i) {
            const Json edge = {{"id", direct[i]}, {"backtrace", i}};
            for (const auto *field : {"linkLibraries","compileDependencies","interfaceLinkLibraries",
                                       "interfaceCompileDependencies"})
                target[field].push_back(edge);
        }
    };
    const auto add_include = [&](const std::string &owner, const std::string &dep, std::size_t site) {
        targets.at(owner)["compileGroups"][0]["includes"].push_back(include_at(roots.at(dep),site));
    };
    if (mode == "fetched_graph_deep") {
        constexpr std::size_t depth = 64;
        for (std::size_t i = 0; i < depth; ++i) {
            const auto name = "Depth" + std::to_string(i);
            construct(name, i ? Strings{"Depth" + std::to_string(i-1)} : Strings{});
            for (std::size_t j = i; j > 0; --j) add_include(name,"Depth"+std::to_string(j-1),0);
        }
        const bool proven = proven_fetched_graph_public_source_links("Depth63",published,
            [&](const std::string &id){return targets.at(id);},
            [&](const Json &node){return roots.at(node.at("name").get<std::string>());});
        require(proven,"Expected arbitrary deep local PUBLIC graph");
        return;
    }
    construct("A", {});
    targets.at("A")["linkLibraries"] = Json::array({Json{{"id","Fetched"},{"backtrace",0}}});
    construct("B", {"A"}); add_include("B", "A", 0);
    construct("C", {"A"}); add_include("C", "A", 0);
    construct("D", {"B","C"});
    add_include("D","B",0); add_include("D","A",0); add_include("D","C",1);
    if (mode == "fetched_graph_wrong_site") targets["D"]["compileGroups"][0]["includes"][2]["backtrace"] = 1;
    else if (mode == "fetched_graph_wrong_order")
        std::swap(targets["D"]["compileGroups"][0]["includes"][1],targets["D"]["compileGroups"][0]["includes"][2]);
    else if (mode == "fetched_graph_extra_include") add_include("D","A",1);
    else if (mode == "fetched_graph_mixed_nonleaf")
        targets["B"]["linkLibraries"].push_back({{"id","Fetched"},{"backtrace",0}});
    else if (mode == "fetched_graph_collision") create_file(roots.at("C") / "a.h", "#pragma once\n");
    else if (mode == "fetched_graph_file_dir_collision") {
        fs::create_directory(roots.at("C") / "a.h");
        create_file(roots.at("C") / "a.h/other.h", "#pragma once\n");
    }
    else if (mode == "fetched_graph_unselected") published.erase("B");
    else if (mode == "fetched_graph_private_edge") targets["C"].erase("interfaceCompileDependencies");
    else if (mode == "fetched_graph_cycle") {
        const Json edge = {{"id","D"},{"backtrace",0}};
        for (const auto *field : {"linkLibraries","compileDependencies","interfaceLinkLibraries",
                                   "interfaceCompileDependencies"})
            targets["A"][field] = Json::array({edge});
    }
    if (mode.rfind("fetched_graph_cpp",0) == 0) {
        const auto standard = mode == "fetched_graph_cpp17" ? "17" : "20";
        for (auto &[id, target] : targets) {
            auto &group = target["compileGroups"][0];
            group["language"] = "CXX";
            group["languageStandard"] = {{"standard",standard}};
            group["compileCommandFragments"] = Json::array({Json{{"fragment", std::string("-std=c++") + standard}}});
            fs::rename(roots.at(id) / (id + ".h"), roots.at(id) / (id + ".hpp"));
        }
        if (mode == "fetched_graph_cpp_mixed") targets["A"]["compileGroups"][0]["language"] = "C";
        else if (mode == "fetched_graph_cpp_mismatch") {
            targets["A"]["compileGroups"][0]["languageStandard"]["standard"] = "17";
            targets["A"]["compileGroups"][0]["compileCommandFragments"][0]["fragment"] = "-std=c++17";
        } else if (mode == "fetched_graph_cpp_gnu")
            targets["A"]["compileGroups"][0]["compileCommandFragments"][0]["fragment"] = "-std=gnu++20";
        else if (mode == "fetched_graph_cpp_extra_flag")
            targets["D"]["compileGroups"][0]["compileCommandFragments"].push_back({{"fragment","-Wall"}});
        else if (mode == "fetched_graph_cpp_implicit")
            targets["D"]["compileGroups"][0].erase("compileCommandFragments");
    }
    std::optional<fs::path> fetched_root;
    if (mode.rfind("fetched_graph_private_fetched_", 0) == 0) {
        fetched_root = canonical_root / "fetched";
        const auto include = *fetched_root / "include";
        fs::create_directories(include);
        create_file(include / "Private.h", "#pragma once\n");
        targets["Fetched"] = {{"name","Fetched"},{"type","STATIC_LIBRARY"},
            {"interfaceIncludes", Json::array({Json{{"path",include.generic_string()}}})}};
        Json edge = {{"id","Fetched"},{"backtrace",1}};
        for (const auto *field : {"linkLibraries","compileDependencies","interfaceLinkLibraries"}) {
            auto &links = targets["D"][field];
            links.insert(links.begin()+1, edge);
        }
        auto &includes = targets["D"]["compileGroups"][0]["includes"];
        includes.insert(includes.begin()+3, include_at(include,1));
        if (mode == "fetched_graph_private_fetched_wrong_site")
            includes[3]["backtrace"] = 0;
        else if (mode == "fetched_graph_private_fetched_public")
            targets["D"]["interfaceCompileDependencies"].push_back(edge);
        else if (mode == "fetched_graph_private_fetched_unproven_origin") fetched_root.reset();
        else if (mode == "fetched_graph_private_fetched_collision")
            create_file(include / "A.h", "#pragma once\n");
        else if (mode == "fetched_graph_private_fetched_system")
            targets["Fetched"]["interfaceIncludes"][0]["isSystem"] = true;
        else if (mode == "fetched_graph_private_fetched_wrong_path")
            targets["Fetched"]["interfaceIncludes"][0]["path"] = roots.at("A").generic_string();
        else if (mode == "fetched_graph_private_fetched_wrong_order")
            std::swap(includes[3],includes[4]);
    }
    const bool proven = proven_fetched_graph_public_source_links("D",published,
        [&](const std::string &id){return targets.at(id);},
        [&](const Json &node){return roots.at(node.at("name").get<std::string>());},
        [&](const std::string &id) -> std::optional<fs::path> {
            return id == "Fetched" ? fetched_root : std::nullopt;
        });
    require(proven == (mode == "fetched_graph_diamond" || mode == "fetched_graph_cpp17" ||
        mode == "fetched_graph_cpp20" || mode == "fetched_graph_private_fetched_proven"),
        "Unexpected PUBLIC graph proof: " + mode);
}

void run(const std::string &mode) {
    if (mode.rfind("fetched_graph_",0) == 0) {
        test_fetched_public_c_graph(mode);
        return;
    }

    if (mode.rfind("fetched_public_c_", 0) == 0) {
        test_fetched_public_c_link(mode);
        return;
    }

    if (mode.rfind("default_", 0) == 0) { test_default_public_layout(mode); return; }
    if (mode.rfind("infer_", 0) == 0) { test_inferred_public_source_graph(mode); return; }
    if (mode == "plan_separate_private_products" || mode == "reject_private_product_public_incoming" ||
        mode == "plan_private_nonleaf_products" || mode == "reject_private_product_public_outgoing" ||
        mode == "reject_private_product_unproven_edge") {
        test_separate_private_products(mode);
        return;
    }

    if (mode == "multiple_public_roots" || mode == "reject_private_selected_product" ||
        mode == "reject_missing_public_root" || mode == "reject_second_public_root_site" ||
        mode == "validate_separate_private_product") {
        test_multiple_public_roots(mode);
        return;
    }
    if (mode == "plan_deep_private_graph") {
        test_deep_private_plan();
        return;
    }
    if (mode == "nested_private_provenance" || mode == "reject_transitive_private_include") {
        test_nested_private_validation(mode == "reject_transitive_private_include");
        return;
    }
    if (mode == "shared_private_provenance" || mode == "wrong_shared_private_site") {
        test_shared_private_validation(mode == "wrong_shared_private_site");
        return;
    }
    if (mode == "plan_private_leaf" || mode == "plan_shared_private_leaf" ||
        mode == "plan_nested_private_graph" || mode == "reject_public_private_leaf" ||
        mode == "reject_hidden_public_link" || mode == "reject_private_cycle" ||
        mode == "reject_unreachable_private_graph") {
        test_private_plan(mode);
        return;
    }
    const fs::path root = fs::absolute("public-header-fixture");
    const std::map<std::string, fs::path> headers{
        {"Root", root / "root/include"}, {"Leaf", root / "leaf/include"}
    };
    const bool cxx = mode == "unproven_cpp_definition";
    std::map<std::string, Target> targets;
    for (const auto &[id, path] : headers) {
        auto &target = targets[id];
        target.name = id;
        target.cxx = cxx;
        target.headers = "placeholder";
    }
    targets.at("Root").dependencies = {"Leaf"};
    const auto add_search_path = [&](const std::string &target, const std::string &owner) {
        auto &item = targets.at(target);
        const auto relative = headers.at(owner).lexically_relative(root);
        const auto setting = ".headerSearchPath(" + swift(relative.generic_string()) + ")";
        item.include_settings.emplace(setting, relative);
        item.settings.push_back(setting);
    };
    add_search_path("Root", "Leaf");
    add_search_path("Leaf", "Leaf");
    if (cxx) targets.at("Leaf").settings.push_back(".define(\"MODE\", to: \"1\")");

    const auto read_target = [&](const std::string &name) {
        auto includes = Json::array({include_at(headers.at(name), 1)});
        if (name == "Root") {
            const std::size_t site = mode == "unproven_link_site" ? 99 : 2;
            includes.push_back(include_at(headers.at("Leaf"), site));
        }
        Json group = {{"language", cxx ? "CXX" : "C"}, {"includes", includes}};
        if (cxx) group["languageStandard"] = {{"standard", "17"}};
        return Json{{"compileGroups", Json::array({group})}};
    };

    const std::string expected = mode == "unproven_link_site"
        ? "PUBLIC includes from the proven direct CMake link"
        : cxx ? "cannot prove PUBLIC C++ definitions or flags" : "";
    try {
        validate_narrow_public_header_graph(
            targets, {{"Root", {"Leaf"}}, {"Leaf", {}}}, {{{"Root", "Leaf"}, 2}},
            headers, "Root", cxx ? "17" : "", root, read_target, normalize);
    } catch (const std::exception &error) {
        require(!expected.empty() && std::string(error.what()).find(expected) != std::string::npos,
                std::string("Unexpected rejection: ") + error.what());
        return;
    }
    require(expected.empty(), "Expected provenance or C++ compile settings rejection");
    for (const auto &[id, target] : targets) {
        require(target.headers == headers.at(id), "Target did not retain its own header root");
        require(target.include_settings.empty() && target.settings.empty(),
                "Proof did not remove redundant cross-target search settings");
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Expected one test case");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
