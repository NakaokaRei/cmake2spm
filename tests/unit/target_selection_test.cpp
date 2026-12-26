#include "target_selection.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

struct Fixture {
    TempDirectory temporary;
    fs::path root = fs::canonical(temporary.path);
    fs::path source = root / "source", build = root / "build", reply = build / "reply";
    Json configuration = {{"targets", Json::array()},
                          {"abstractTargets", Json::array()},
                          {"projects", Json::array({Json{{"name", "Example"}}})}};

    Fixture() {
        fs::create_directories(source);
        fs::create_directories(reply);
    }

    void target(const std::string &name, const std::string &id, const std::string &type,
                const std::string &source_path = ".", const std::string &build_path = ".") {
        const auto filename = id + ".json";
        configuration["targets"].push_back({{"name", name}, {"id", id}, {"jsonFile", filename}});
        create_file(reply / filename, Json{{"type", type},
                    {"paths", {{"source", source_path}, {"build", build_path}}}}.dump());
    }

    TargetSelection select(const Options &options) const {
        return select_targets(options, configuration, reply, source, build);
    }
};

void single_target() {
    Fixture fixture;
    fixture.target("One", "one", "STATIC_LIBRARY");
    fixture.target("Two", "two", "STATIC_LIBRARY");
    fixture.configuration["abstractTargets"].push_back({{"id", "interface"}, {"name", "Interface"}});
    Options options;
    options.target = "Two";
    options.module_name = "Renamed";
    const auto result = fixture.select(options);
    check(result.selected_id == "two" && result.package_name == "Renamed", "Wrong selected target");
    check(result.entries.size() == 2 && result.abstract_entries.count("interface") == 1,
          "Lost target entry");
    options.target = "Missing";
    rejects([&] { fixture.select(options); }, "CMake target not found");
}

void multi_target() {
    Fixture fixture;
    fixture.target("One", "one", "STATIC_LIBRARY");
    fixture.target("Two", "two", "STATIC_LIBRARY", "subproject", "subproject");
    fixture.target("Utility", "utility", "UTILITY");
    fixture.target("External", "external", "STATIC_LIBRARY", ".", "_deps/other");
    fixture.target("Outside", "outside", "STATIC_LIBRARY", "../outside", ".");
    Options options;
    options.multiple_products = true;
    options.export_dependency_headers = true;
    auto result = fixture.select(options);
    check(result.package_name == "Example" && result.selected_products == std::set<std::string>{"one", "two"},
          "Automatic selection included unowned or unsupported targets");
    options.product_targets = {"Two"};
    result = fixture.select(options);
    check(result.selected_products == std::set<std::string>{"two"} && result.selected_id == "two",
          "Explicit selection did not select exactly one target");
    options.product_targets = {"External"};
    rejects([&] { fixture.select(options); }, "Not a project-owned");
    options.product_targets = {"One", "One"};
    rejects([&] { fixture.select(options); }, "Duplicate CMake target selection");
    fixture.target("Runner", "runner", "EXECUTABLE");
    options.product_targets.clear();
    rejects([&] { fixture.select(options); }, "Automatic PUBLIC header export requires only local static library products");
}

void duplicate_ids() {
    Fixture fixture;
    fixture.target("One", "one", "STATIC_LIBRARY");
    Options options;
    options.target = "One";
    fixture.configuration["abstractTargets"].push_back({{"id", "one"}, {"name", "Abstract"}});
    rejects([&] { fixture.select(options); }, "Duplicate CMake target ID");
    fixture.configuration["abstractTargets"] = Json::array();
    fixture.target("One", "two", "STATIC_LIBRARY");
    rejects([&] { fixture.select(options); }, "Ambiguous CMake target");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "single_target") single_target();
        else if (name == "multi_target") multi_target();
        else if (name == "duplicate_ids") duplicate_ids();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
