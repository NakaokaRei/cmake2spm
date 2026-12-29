#include "files.hpp"
#include "cmake.hpp"
#include "target_selection.hpp"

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
    try { action(); }
    catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

struct Fixture {
    TempDirectory temporary;
    const fs::path base = fs::canonical(temporary.path);
    const fs::path source = base / "source", build = base / "build";
    Fixture() {
        fs::create_directories(source / "include");
        fs::create_directories(build / "configured");
        create_file(source / "include" / "existing.h", "#define EXISTING 1\n");
        create_file(build / "configured" / "version.h", "#define VERSION 42\n");
    }
};

void configured_and_existing() {
    Fixture f;
    auto plan = plan_prebuilt_headers(f.source,
        {"generate=include/existing.h", "generate=configured/version.h", "generate=include/version.h"},
        {"configured/version.h=include/version.h"});
    check(plan.supplied.at("generate").size() == 3, "Lost declared inputs");
    check(plan.pending_configured_headers.size() == 2, "Wrong pending header plan");
    auto staged = stage_generated_headers(f.source, f.build, {"configured/version.h=include/version.h"});
    check(staged.build_inputs == std::set<fs::path>{f.build / "configured/version.h"}, "Wrong build input");
    check(staged.destinations == plan.pending_configured_headers, "Wrong staged destinations");
    verify_configured_prebuilt_headers(f.source, plan, staged);
}

void missing_and_unproven() {
    Fixture f;
    rejects([&] { plan_prebuilt_headers(f.source, {"generate=include/missing.h"},
                                       {"configured/version.h=include/version.h"}); }, "must already exist");
    auto plan = plan_prebuilt_headers(f.source, {"generate=include/version.h"},
                                     {"configured/version.h=include/version.h"});
    // A file produced incidentally by configure is not enough; the staged
    // generated-header operation must prove its exact destination.
    create_file(f.source / "include/version.h", "#define VERSION 42\n");
    rejects([&] { verify_configured_prebuilt_headers(f.source, plan, {}); }, "explicitly staged");
    fs::remove(f.source / "include/version.h");
    auto staged = stage_generated_headers(f.source, f.build, {"configured/version.h=include/version.h"});
    fs::remove(f.source / "include/version.h");
    rejects([&] { verify_configured_prebuilt_headers(f.source, plan, staged); }, "explicitly staged");
}

void invalid_paths_and_duplicates() {
    Fixture f;
    fs::create_symlink(f.source / "include/existing.h", f.source / "include/link.h");
    rejects([&] { plan_prebuilt_headers(f.source, {"generate=include/link.h"},
                                       {"configured/version.h=include/link.h"}); }, "must already exist");
    rejects([&] { plan_prebuilt_headers(f.source, {"generate=../version.h"}, {"configured/version.h"}); }, "must already exist");
    rejects([&] { plan_prebuilt_headers(f.source, {"generate=include/version.h", "generate=include/version.h"},
                                       {"configured/version.h=include/version.h"}); }, "Duplicate prebuilt header");
    rejects([&] { stage_generated_headers(f.source, f.build, {"configured/missing.h"}); }, "Missing generated header");
    rejects([&] { stage_generated_headers(f.source, f.build, {"configured/version.h=include/existing.h"}); },
            "alias would overwrite");
}
Json configured_target(const Fixture &f) {
    return {{"type", "STATIC_LIBRARY"}, {"sources", Json::array({{{"path", (f.build / "configured/version.h").string()}}})},
            {"compileGroups", Json::array({{{"includes", Json::array({{{"path", (f.build / "configured").string()}}})}}})},
            {"interfaceIncludes", Json::array({{{"path", (f.source / "configured").string()}}, {{"path", (f.build / "configured").string()}}})}};
}
void inferred_configured_headers() {
    Fixture f; fs::create_directories(f.source / "configured");
    auto target = configured_target(f);
    const auto inferred = infer_configured_headers(target, f.source, f.source, f.build);
    check(inferred == Strings{"configured/version.h"}, "Wrong automatic configured header");
    const auto staged = stage_generated_headers(f.source, f.build, inferred);
    check(read_public_include(target, f.source, f.build, &staged.build_inputs) == f.source / "configured", "Source and build public includes were not merged");
    rejects([&] { read_public_include(target, f.source, f.build); }, "not the build tree");
}
void rejects_inferred_configured_headers() {
    Fixture f;
    auto target = configured_target(f);
    create_file(f.build / "configured/unlisted.h", "#define OTHER 0\n");
    rejects([&] { infer_configured_headers(target, f.source, f.source, f.build); }, "unproven file");
    fs::remove(f.build / "configured/unlisted.h");
    target["orderDependencies"] = Json::array({{{"id", "utility"}}});
    rejects([&] { infer_configured_headers(target, f.source, f.source, f.build); }, "no build dependencies");
    target.erase("orderDependencies");
    fs::create_directories(f.source / "configured"); create_file(f.source / "configured/version.h", "#define OTHER 0\n");
    rejects([&] { infer_configured_headers(target, f.source, f.source, f.build); }, "overwrite or alias");
    fs::remove(f.source / "configured/version.h");
    fs::remove(f.build / "configured/version.h");
    rejects([&] { infer_configured_headers(target, f.source, f.source, f.build); }, "existing non-compiling build header");
}

struct DefaultFixture {
    TempDirectory temporary;
    fs::path base = fs::canonical(temporary.path), source = base / "source", build = base / "build", reply = build / "reply";
    Json configuration = {{"targets", Json::array()}, {"projects", Json::array({{{"name", "ConfiguredProducts"}}})}};
    std::map<std::string, Json> targets;
    Options options;
    DefaultFixture() {
        fs::create_directories(source);
        fs::create_directories(reply);
        options.multiple_products = true;
        add("Left", "left", true);
        add("Right", "right", true);
        add("Plain", "plain", false);
    }
    void add(const std::string &name, const std::string &directory, bool generated) {
        const auto src = source / directory, gen = build / directory / "include";
        fs::create_directories(src / "include");
        fs::create_directories(gen);
        const auto id = name + "-id";
        Json includes = Json::array({{{"path", (src / "include").string()}}});
        Json sources = Json::array({{{"path", (src / "answer.c").string()}, {"compileGroupIndex", 0}}});
        if (generated) {
            const auto header = gen / "configured.h";
            create_file(header, "#define VALUE 17\n");
            sources.push_back({{"path", header.string()}});
            includes.push_back({{"path", gen.string()}});
        }
        targets[name] = {{"name", name}, {"type", "STATIC_LIBRARY"}, {"id", id},
                         {"paths", {{"source", directory}, {"build", directory}}}, {"sources", sources},
                         {"interfaceIncludes", includes}, {"compileGroups", Json::array({{{"includes", includes}}})}};
        configuration["targets"].push_back({{"name", name}, {"id", id}, {"jsonFile", name + ".json"}});
    }
    std::optional<ConfiguredHeaderPlan> plan() const {
        for (const auto &[name, target] : targets) {
            fs::remove(reply / (name + ".json"));
            create_file(reply / (name + ".json"), target.dump());
        }
        return infer_default_configured_headers(options, configuration, reply, source, source, build);
    }
};

void default_independent_products() {
    DefaultFixture f;
    auto plan = f.plan();
    check(plan.has_value(), "Independent configure headers should be inferred");
    check(plan->generated == Strings{"left/include/configured.h", "right/include/configured.h"}, "Wrong union of generated inputs");
    check(plan->by_target.size() == 2 && plan->by_target.at("Left-id") == std::set<fs::path>{f.build / "left/include/configured.h"} &&
          plan->by_target.at("Right-id") == std::set<fs::path>{f.build / "right/include/configured.h"}, "Lost per-target proof");
    check(!exists_any(f.source / "left/include/configured.h"), "Preflight wrote a source input");
    f.options.product_targets = {"Left"};
    plan = f.plan();
    check(plan && plan->generated == Strings{"left/include/configured.h"} && plan->by_target.size() == 1, "Selected root leaked another generated header");
    f.options.product_targets = {"Plain"};
    check(!f.plan(), "Unexpected inference for ordinary target");
}

void rejects_cross_product_configured_headers() {
    DefaultFixture f;
    f.targets.at("Plain").at("compileGroups").at(0).at("includes").push_back({{"path", (f.build / "left/include").string()}});
    check(!f.plan(), "Unproven cross-product build include was inferred");
    f.targets.at("Plain").at("compileGroups").at(0).at("includes") = Json::array({{{"path", (f.source / "plain/include").string()}}});
    f.targets.at("Right")["orderDependencies"] = Json::array({{{"id", "utility"}}});
    check(!f.plan(), "Build utility should not be inferred by default");
    f.targets.at("Right").erase("orderDependencies");
    create_file(f.build / "right/include/unproven.h", "#define EXTRA 1\n");
    check(!f.plan(), "Unlisted generated header should not be inferred");
    check(!exists_any(f.source / "left/include/configured.h"), "Failed preflight wrote a staged input");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "configured_and_existing") configured_and_existing();
        else if (name == "missing_and_unproven") missing_and_unproven();
        else if (name == "invalid_paths_and_duplicates") invalid_paths_and_duplicates();
        else if (name == "inferred_configured_headers") inferred_configured_headers();
        else if (name == "rejects_inferred_configured_headers") rejects_inferred_configured_headers();
        else if (name == "default_independent_products") default_independent_products();
        else if (name == "rejects_cross_product_configured_headers") rejects_cross_product_configured_headers();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
