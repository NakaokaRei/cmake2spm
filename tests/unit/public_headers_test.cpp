#include "public_headers.hpp"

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
    if (mode == "reject_nested_private_leaf" || mode == "reject_public_private_leaf") {
        if (mode == "reject_nested_private_leaf") {
            graph.at("Detail").insert("Nested");
            graph.emplace("Nested", std::set<std::string>{});
            inward.emplace(std::make_pair("Detail", "Nested"), 13);
        } else {
            graph.at("Root").insert("Detail");
            outward.emplace(std::make_pair("Root", "Detail"), 11);
        }
        try {
            (void)plan_scoped_private_header_leaves(graph, outward, inward, "Root");
        } catch (const std::exception &error) {
            require(std::string(error.what()).find("only link from the PUBLIC graph and have no source dependencies") !=
                    std::string::npos, error.what());
            return;
        }
        throw std::runtime_error("Expected a nested or publicly exposed private leaf to be rejected");
    }
    const auto result = plan_scoped_private_header_leaves(graph, outward, inward, "Root");
    require(result.size() == 1 && result.at("Detail").owner_link_sites == expected,
            "Expected exactly one scoped private leaf with its exact direct link site per owner");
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
    const auto plan = plan_scoped_private_header_leaves(graph, public_links, private_links, "Root");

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

void run(const std::string &mode) {
    if (mode == "shared_private_provenance" || mode == "wrong_shared_private_site") {
        test_shared_private_validation(mode == "wrong_shared_private_site");
        return;
    }
    if (mode == "plan_private_leaf" || mode == "plan_shared_private_leaf" ||
        mode == "reject_nested_private_leaf" || mode == "reject_public_private_leaf") {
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
