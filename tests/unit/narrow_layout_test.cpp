#include "narrow_layout.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}
fs::path portable_key(const fs::path &path) {
    auto key = path.lexically_normal().generic_string();
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return fs::path(key);
}

void private_hidden_graph_proof() {
    std::map<std::string, Target> converted;
    converted["left"].reachable = {"mid", "leaf"};
    converted["right"].reachable = {"leaf"};
    converted["mid"].reachable = {"leaf"};
    converted["leaf"] = Target{};
    converted["left"].dependencies = {"mid"};
    converted["right"].dependencies = {"leaf"};
    converted["mid"].dependencies = {"leaf"};
    std::map<std::string, std::set<std::string>> links{
        {"left", {"mid"}}, {"right", {"leaf"}}, {"mid", {"leaf"}}, {"leaf", {}}};
    auto direct = links;
    const std::set<std::string> roots{"left", "right"};
    const auto infer = [&] { return infer_private_hidden_targets(converted, roots, links, direct); };
    check(infer() == std::set<std::string>{"leaf", "mid"}, "Nested shared PRIVATE graph was not proved");
    check(infer_private_hidden_targets(converted, {"left", "right", "mid"}, links, direct) ==
          std::set<std::string>{"leaf"}, "A separately selected root was hidden");
    direct["left"].insert("leaf");
    check(infer().empty(), "Unproven direct link accepted");
    direct = links;
    converted["right"].dependencies.push_back("mid");
    check(infer().empty(), "Extra emitted edge accepted");
    converted["right"].dependencies.pop_back();
    converted["unreachable"] = Target{};
    check(infer().empty(), "Unreachable target accepted");
    converted.erase("unreachable");
    links["right"] = {"missing"};
    direct = links;
    check(infer().empty(), "Unevaluated dependency accepted");
}

void single_layout() {
    TempDirectory work;
    const auto root = fs::canonical(work.path);
    fs::create_directories(root / "lib/include");
    fs::create_directories(root / "lib/src");
    Target target;
    target.name = "Library";
    target.headers = root / "lib/include";
    target.source_inputs = {"lib/src/second.c", "lib/src/first.c"};
    target.settings = {".headerSearchPath(\"lib/include\")"};
    target.include_settings.emplace(target.settings.front(), "lib/include");
    std::map<std::string, Target> converted{{"library", target}};
    const std::set<std::string> hidden;
    std::map<std::string, std::set<std::string>> private_links, direct_links;
    const std::map<std::string, ScopedPrivateHeaderNode> private_nodes;
    const TargetHeaderFiles private_headers;
    const std::vector<fs::path> public_roots;
    NarrowLayoutPlan plan;
    apply_narrow_target_layout(root, converted, {
        false, false, false, hidden, private_links, direct_links, private_nodes, private_headers, public_roots
    }, plan, portable_key);
    const auto &result = converted.at("library");
    check(result.directory == "lib", "Wrong narrow target directory");
    check(result.sources == Strings{swift("src/first.c"), swift("src/second.c")}, "Wrong relative sources");
    check(result.settings == Strings{".headerSearchPath(\"include\")"}, "Wrong relative include");
    check(plan.header_parents.empty() && plan.private_copies.empty(), "Unexpected staged headers");
}

struct FacadeFixture {
    TempDirectory work;
    fs::path root = fs::canonical(work.path);
    fs::path destination = root / "SwiftPMPrivateProducts";
    std::map<std::string, Target> converted;
    TargetHeaderFiles private_headers, public_headers;
    std::set<std::string> roots{"owner"}, selected{"leaf"};
    Strings products{"owner", "leaf"};
    std::map<fs::path, std::string> module_maps;
    std::map<std::string, std::string> facades;
    FacadeFixture() {
        Target leaf;
        leaf.name = "Hidden";
        leaf.headers = root / "hidden/SwiftPMHeaders/Hidden";
        Target owner;
        owner.name = "Owner";
        owner.dependencies = {swift("Hidden")};
        converted.emplace("leaf", leaf);
        converted.emplace("owner", owner);
        private_headers["leaf"].emplace("hidden/Hidden.h", root / "hidden/include/hidden/Hidden.h");
        module_maps.emplace(leaf.headers / "module.modulemap", leaf.name);
    }
    void plan() {
        plan_private_product_facades(root, destination, converted, selected, private_headers,
                                     public_headers, roots, products, module_maps, facades, portable_key);
    }
};

void facade_layout() {
    FacadeFixture fixture;
    fixture.plan();
    const auto &leaf = fixture.converted.at("leaf");
    check(leaf.name == "Hidden_cmake2spm_impl", "Implementation was not renamed");
    check(fixture.converted.at("owner").dependencies == Strings{swift(leaf.name)}, "Owner links facade");
    const auto id = fixture.facades.at("leaf");
    const auto &facade = fixture.converted.at(id);
    check(facade.name == "Hidden" && facade.dependencies == Strings{swift(leaf.name)}, "Wrong facade");
    check(facade.sources == Strings{swift("shim.c")}, "Wrong facade source");
    check(fixture.products == Strings{"owner", id} && fixture.roots.count(id), "Wrong exported product roots");
    check(fixture.public_headers.at(id) == fixture.private_headers.at("leaf"), "Wrong facade headers");
    check(fixture.module_maps.at(leaf.headers / "module.modulemap") == leaf.name, "Wrong private module map");
}

void cpp_facade_layout() {
    FacadeFixture fixture;
    fixture.converted.at("leaf").cxx = true;
    fixture.plan();
    const auto &facade = fixture.converted.at(fixture.facades.at("leaf"));
    check(facade.cxx && facade.sources == Strings{swift("shim.cpp")},
          "C++ implementation needs a C++ facade translation unit");
}

void cpp_math_facade_layout() {
    FacadeFixture fixture;
    auto &implementation = fixture.converted.at("leaf");
    implementation.cxx = true;
    implementation.libraries = {".linkedLibrary(\"m\")"};
    fixture.plan();
    check(implementation.libraries == Strings{".linkedLibrary(\"m\")"},
          "The native math link must remain on the implementation");
    const auto &facade = fixture.converted.at(fixture.facades.at("leaf"));
    check(facade.libraries.empty(), "Facade must not duplicate linker settings");
    check(fixture.converted.at("owner").libraries.empty(), "Owner must not duplicate linker settings");
}

void nested_facade_layout() {
    // Both orderings of the selected IDs must preserve dependency identity.
    for (const auto &child_id : {std::string("a-child"), std::string("z-child")}) {
        FacadeFixture fixture;
        auto &parent = fixture.converted.at("leaf");
        parent.cxx = true;
        parent.dependencies = {swift("Detail")};
        Target child;
        child.name = "Detail";
        child.cxx = true;
        child.headers = fixture.root / "detail/SwiftPMHeaders/Detail";
        child.libraries = {".linkedLibrary(\"m\")"};
        fixture.converted.emplace(child_id, child);
        fixture.module_maps.emplace(child.headers / "module.modulemap", child.name);
        fixture.private_headers[child_id].emplace("detail/Detail.hpp", fixture.root / "detail/include/detail/Detail.hpp");
        fixture.selected.insert(child_id);
        fixture.products.push_back(child_id);
        fixture.plan();
        check(parent.dependencies == Strings{swift("Detail_cmake2spm_impl")},
              "Implementation must link the child implementation, not its facade");
        check(fixture.converted.at(fixture.facades.at("leaf")).dependencies ==
              Strings{swift("Hidden_cmake2spm_impl")}, "Parent facade must link only its own implementation");
        check(fixture.converted.at(fixture.facades.at(child_id)).dependencies ==
              Strings{swift("Detail_cmake2spm_impl")}, "Child facade must link only its own implementation");
        check(fixture.converted.at(child_id).libraries == Strings{".linkedLibrary(\"m\")"},
              "Native library must remain on child implementation");
        check(fixture.converted.at(fixture.facades.at(child_id)).libraries.empty(),
              "Child facade must not duplicate native link");
    }
}

void rejected_facade_layout() {
    FacadeFixture fixture;
    fs::create_directory(fixture.root / "swiftpmprivateproducts");
    rejects([&] { fixture.plan(); }, "Private product facade directory already exists");
    fs::remove(fixture.root / "swiftpmprivateproducts");
    fixture.converted.at("owner").name = "Hidden_cmake2spm_impl";
    rejects([&] { fixture.plan(); }, "Private implementation module name collides");
    fixture.converted.at("owner").name = "Owner";
    fixture.converted.at("leaf").libraries = {".linkedLibrary(\"m\")"};
    rejects([&] { fixture.plan(); }, "cannot link additional libraries");
    fixture.converted.at("leaf").cxx = true;
    fixture.converted.at("leaf").libraries.push_back(".linkedLibrary(\"dl\")");
    rejects([&] { fixture.plan(); }, "cannot link additional libraries");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "single_layout") single_layout();
        else if (name == "private_hidden_graph_proof") private_hidden_graph_proof();
        else if (name == "facade_layout") facade_layout();
        else if (name == "cpp_facade_layout") cpp_facade_layout();
        else if (name == "cpp_math_facade_layout") cpp_math_facade_layout();
        else if (name == "nested_facade_layout") nested_facade_layout();
        else if (name == "rejected_facade_layout") rejected_facade_layout();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
