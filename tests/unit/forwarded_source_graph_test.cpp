#include "forwarded_source_graph.hpp"
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;
namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
Json node() {
    return {{"type", "STATIC_LIBRARY"}, {"backtraceGraph", {
        {"commands", Json::array({"target_link_libraries"})},
        {"nodes", Json::array({Json{{"command", 0}}, Json{{"command", 0}}})}
    }}};
}
void edge(Json &owner, const std::string &child, int site = 0) {
    Json link = {{"id", child}, {"backtrace", site}};
    for (const auto *key : {"linkLibraries", "interfaceLinkLibraries", "compileDependencies", "dependencies"})
        owner[key].push_back(link);
}
struct Fixture {
    std::map<std::string, Json> nodes{{"A", node()}, {"B", node()}, {"C", node()}, {"D", node()}};
    Fixture() {
        edge(nodes["A"], "B");
        edge(nodes["A"], "C", 1);
        edge(nodes["B"], "D");
        nodes["A"]["dependencies"].push_back({{"id", "D"}, {"backtrace", 0}});
    }
    auto prove() {
        return prove_forwarded_source_graph("A", [&](const std::string &id) -> std::optional<Json> {
            const auto found = nodes.find(id);
            if (found == nodes.end()) return {};
            return found->second;
        });
    }
};
void deep() {
    Fixture fixture;
    check(fixture.prove() == std::optional<std::set<std::string>>(std::set<std::string>{"B", "C", "D"}),
          "Lost the proven recursive source closure");
    edge(fixture.nodes["C"], "D");
    check(fixture.prove().has_value(), "Shared descendant within one branch should be proven once");
}
void rejects() {
    Fixture fixture;
    fixture.nodes["B"]["interfaceCompileDependencies"] = fixture.nodes["B"]["compileDependencies"];
    check(!fixture.prove(), "Accepted PUBLIC propagation");
    fixture = Fixture{};
    fixture.nodes["A"]["dependencies"].back()["backtrace"] = 1;
    check(!fixture.prove(), "Accepted wrong transitive build dependency provenance");
    fixture = Fixture{};
    edge(fixture.nodes["D"], "A");
    check(!fixture.prove(), "Accepted a cycle");
    fixture = Fixture{};
    edge(fixture.nodes["B"], "Missing");
    check(!fixture.prove(), "Accepted an unowned target");
    fixture = Fixture{};
    fixture.nodes["C"]["type"] = "SHARED_LIBRARY";
    check(!fixture.prove(), "Accepted a shared library");
    fixture = Fixture{};
    fixture.nodes["A"]["compileDependencies"].erase(0);
    check(!fixture.prove(), "Accepted missing compile edge");
    fixture = Fixture{};
    fixture.nodes["C"]["interfaceLinkDirectories"] = Json::array({Json{{"path", "/unexpected"}}});
    check(!fixture.prove(), "Accepted extra link directory");
}
void interface_tree() {
    std::map<std::string, Json> nodes{{"Top", node()}, {"Inner", node()}, {"A", node()}, {"B", node()}, {"C", node()}};
    nodes["Top"]["type"] = "INTERFACE_LIBRARY";
    nodes["Inner"]["type"] = "INTERFACE_LIBRARY";
    const auto forward = [&](const std::string &owner, const std::string &child) {
        const Json link = {{"id", child}, {"backtrace", 0}};
        nodes[owner]["interfaceLinkLibraries"].push_back(link);
        nodes[owner]["interfaceCompileDependencies"].push_back(link);
    };
    forward("Top", "Inner");
    forward("Top", "C");
    forward("Inner", "B");
    forward("Inner", "A");
    const auto prove = [&](bool mapped = false) {
        return prove_forwarded_interface_tree("Top", [&](const std::string &id) -> std::optional<Json> {
            if (!nodes.count(id)) return {};
            return nodes.at(id);
        }, [mapped](const std::string &id, const Json &) { return mapped && id == "A"; });
    };
    check(prove() == std::optional<std::vector<std::string>>({"B", "A", "C"}), "Lost direct traversal order");
    auto original = nodes;
    forward("Inner", "Top");
    check(!prove(), "Accepted wrapper cycle");
    nodes = original;
    forward("Inner", "C");
    check(!prove(), "Accepted repeated explicit static link");
    nodes = original;
    nodes["Inner"]["interfaceIncludes"] = Json::array({Json{{"path", "/extra"}}});
    check(!prove(), "Accepted additional usage requirements");
    nodes = original;
    nodes["Inner"]["interfaceCompileDependencies"].erase(0);
    check(!prove(), "Accepted incomplete compile evidence");
    nodes = original;
    nodes["A"]["imported"] = true;
    check(!prove(), "Accepted imported target");
    check(prove(true) == std::optional<std::vector<std::string>>({"B", "A", "C"}),
          "Rejected an independently authorized imported static leaf");
    nodes["A"]["type"] = "SHARED_LIBRARY";
    check(!prove(true), "Accepted imported shared library as static leaf");
    nodes["A"]["type"] = "INTERFACE_LIBRARY";
    check(!prove(true), "Accepted imported INTERFACE wrapper");
    nodes = original;
    nodes["B"]["imported"] = true;
    check(!prove(true), "Accepted unauthorized imported static leaf");
    nodes = original;
    nodes.erase("B");
    check(!prove(), "Accepted unknown target");
}
void utility_leaf() {
    auto original = node();
    original["backtraceGraph"]["commands"][0] = "add_dependencies";
    const Json edge = {{"id", "Definitions"}, {"backtrace", 0}};
    original["dependencies"] = Json::array({edge});
    original["orderDependencies"] = Json::array({edge});
    auto value = original;
    const auto prove = [&] { return prove_forwarded_utility_leaf(value, [](const std::string &id) { return id == "Definitions"; }); };
    check(prove(), "Rejected explicitly authorized utility leaf");
    value["dependencies"].push_back(edge);
    check(!prove(), "Accepted duplicate dependency");
    value = original;
    value["orderDependencies"][0]["id"] = "Other";
    value["dependencies"][0]["id"] = "Other";
    check(!prove(), "Accepted undeclared utility");
    value = original;
    value["backtraceGraph"]["commands"][0] = "target_link_libraries";
    check(!prove(), "Accepted non-order dependency provenance");
    value = original;
    value["linkLibraries"] = Json::array({edge});
    check(!prove(), "Accepted additional compiled link");
    value = original;
    value["dependencies"][0]["backtrace"] = 1;
    check(!prove(), "Accepted mismatched provenance");
    value = original;
    value["orderDependencies"][0]["fromDependency"] = true;
    value["dependencies"] = value["orderDependencies"];
    check(!prove(), "Accepted inherited utility dependency");
}
void math() {
    Fixture fixture;
    const Json link = {{"fragment", "m"}, {"backtrace", 1}};
    fixture.nodes["D"]["linkLibraries"].push_back(link);
    fixture.nodes["D"]["interfaceLinkLibraries"].push_back(link);
    check(fixture.prove().has_value(), "Rejected the direct native math leaf");
    fixture.nodes["D"]["linkLibraries"][0]["fragment"] = "unknown";
    fixture.nodes["D"]["interfaceLinkLibraries"][0]["fragment"] = "unknown";
    check(!fixture.prove(), "Accepted arbitrary link flag");
    fixture = Fixture{};
    fixture.nodes["D"]["linkLibraries"].push_back(link);
    check(!fixture.prove(), "Accepted unmatched math interface");
    fixture.nodes["D"]["interfaceLinkLibraries"].push_back(link);
    fixture.nodes["D"]["linkLibraries"].push_back(link);
    fixture.nodes["D"]["interfaceLinkLibraries"].push_back(link);
    check(!fixture.prove(), "Accepted duplicate direct math links");
}
}
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "deep") deep();
        else if (name == "rejects") rejects();
        else if (name == "math") math();
        else if (name == "interface_tree") interface_tree();
        else if (name == "utility_leaf") utility_leaf();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
