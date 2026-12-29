#include "configured_headers.hpp"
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

void root_configure_trace_headers() {
    Fixture f;
    create_file(f.source / "CMakeLists.txt", "cmake_minimum_required(VERSION 4.5)\n");
    create_file(f.source / "version.h.in", "#define VERSION @VERSION@\n");
    auto target = configured_target(f);
    target["paths"] = {{"source", "."}, {"build", "."}};
    target["sources"] = Json::array();
    const auto trace = f.build / "cmake2spm-configure-trace.jsonl";
    const auto output = f.build / "configured/version.h";
    const Json valid = {{"cmd", "configure_file"}, {"file", (f.source / "CMakeLists.txt").string()},
                        {"frame", 1}, {"global_frame", 1}, {"args", Json::array({"version.h.in", output.string()})}};
    const auto write = [&](const std::vector<Json> &records) {
        fs::remove(trace);
        std::string data = "{\"version\":{\"major\":1,\"minor\":2}}\n";
        for (const auto &record : records) data += record.dump() + "\n";
        create_file(trace, data);
    };
    const auto infer = [&] { return infer_configured_headers(target, f.source, f.source, f.build, false, true); };
    write({valid});
    check(infer() == Strings{"configured/version.h"}, "Root configure_file trace did not prove unlisted header");
    rejects([&] { infer_configured_headers(target, f.source, f.source, f.build); }, "No evaluated");
    auto nested = valid; nested["global_frame"] = 2;
    write({nested});
    rejects(infer, "No evaluated");
    auto relative = valid; relative["args"][1] = "configured/version.h";
    write({relative});
    rejects(infer, "No evaluated");
    write({valid, relative});
    rejects(infer, "No evaluated");
    write({valid, valid});
    rejects(infer, "No evaluated");
    write({valid, nested});
    rejects(infer, "No evaluated");
    auto mutation = valid; mutation["cmd"] = "file";
    mutation["args"] = Json::array({"WRITE", output.string(), "new contents"});
    write({valid, mutation});
    rejects(infer, "No evaluated");
    write({valid});
    create_file(f.build / "configured/unproven.h", "#define UNKNOWN 1\n");
    rejects(infer, "unproven file");
    fs::remove(f.build / "configured/unproven.h");
    fs::create_directories(f.source / "configured");
    create_file(f.source / "configured/version.h", "#define SHADOW 0\n");
    rejects(infer, "overwrite or alias");
}
void default_root_trace_requires_single_owner() {
    Fixture f;
    create_file(f.source / "CMakeLists.txt", "CONFIGURE_FILE(version.h.in configured/version.h)\n");
    check(may_trace_root_configured_headers(f.source), "Case-insensitive trace collection hint was lost");
    create_file(f.source / "version.h.in", "#define VERSION @VERSION@\n");
    const auto reply = f.build / "reply";
    fs::create_directories(reply);
    auto root = configured_target(f);
    root["name"] = "Root"; root["id"] = "Root-id";
    root["paths"] = {{"source", "."}, {"build", "."}};
    root["sources"] = Json::array();
    create_file(reply / "root.json", root.dump());
    const Json trace = {{"cmd", "configure_file"}, {"file", (f.source / "CMakeLists.txt").string()},
                        {"frame", 1}, {"global_frame", 1},
                        {"args", Json::array({"version.h.in", (f.build / "configured/version.h").string()})}};
    create_file(f.build / "cmake2spm-configure-trace.jsonl", "{\"version\":{\"major\":1}}\n" + trace.dump() + "\n");
    Json configuration = {{"targets", Json::array({{{"id", "Root-id"}, {"name", "Root"}, {"jsonFile", "root.json"}}})},
                          {"projects", Json::array({{{"name", "Root"}}})}};
    Options options; options.multiple_products = true;
    const auto infer = [&](bool traced) {
        return infer_default_configured_headers(options, configuration, reply, f.source, f.source, f.build, traced);
    };
    const auto plan = infer(true);
    check(plan && plan->generated == Strings{"configured/version.h"} && plan->by_target.size() == 1,
          "Standalone default traced header was not attributed to the root");
    check(!infer(false), "Unlisted file inferred without the actual trace");
    auto other = root; other["name"] = "Other"; other["id"] = "Other-id";
    create_file(reply / "other.json", other.dump());
    configuration["targets"].push_back({{"id", "Other-id"}, {"name", "Other"}, {"jsonFile", "other.json"}});
    options.product_targets = {"Root"};
    check(!infer(true), "Traced unlisted header accepted with multiple possible owners");
    check(!exists_any(f.source / "configured/version.h"), "Default trace preflight wrote a file");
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
void default_public_configured_graph() {
    DefaultFixture f;
    auto &leaf = f.targets.at("Left");
    const auto old = f.build / "left/include/configured.h";
    const auto file = f.build / "left/private/configured.h";
    fs::create_directories(file.parent_path());
    fs::rename(old, file);
    leaf["sources"][1]["path"] = file.string();
    leaf["compileGroups"][0]["includes"][1]["path"] = file.parent_path().string();
    leaf["interfaceIncludes"].erase(1);
    auto &root = f.targets.at("Plain");
    root["backtraceGraph"] = {{"commands", Json::array({"target_link_libraries"})},
                               {"nodes", Json::array({{{"command", 0}}})}};
    const Json edge = {{"id", "Left-id"}, {"backtrace", 0}};
    for (const auto *key : {"linkLibraries", "compileDependencies", "interfaceLinkLibraries",
                            "interfaceCompileDependencies", "dependencies"})
        root[key] = Json::array({edge});
    f.options.product_targets = {"Plain", "Left"};
    auto plan = f.plan();
    check(plan && plan->public_graph && plan->generated == Strings{"left/private/configured.h"} &&
          plan->by_target.at("Left-id") == std::set<fs::path>{file},
          "Proven PUBLIC graph lost owner-private configured header");
    f.options.multiple_products = false;
    f.options.target = "Plain";
    plan = f.plan();
    check(plan && plan->public_graph && plan->generated == Strings{"left/private/configured.h"},
          "Single named PUBLIC root lost owner-private configured header");
    leaf["interfaceIncludes"].push_back({{"path", file.parent_path().string()}});
    check(!f.plan(), "Public build include must not be inferred as private");
    leaf["interfaceIncludes"].erase(1);
    root["compileGroups"][0]["includes"].push_back({{"path", file.parent_path().string()}});
    check(!f.plan(), "Another target's build include must not be inferred");
    root["compileGroups"][0]["includes"].erase(1);
    root["interfaceCompileDependencies"][0]["backtrace"] = 3;
    check(!f.plan(), "Unproven PUBLIC edge must not infer headers");
}

void exact_private_configured_include_proof() {
    Fixture f;
    auto target = configured_target(f);
    target["interfaceIncludes"] = Json::array({{{"path", (f.source / "include").string()}}});
    target["backtraceGraph"] = {{"commands", Json::array({"target_include_directories"})},
                                 {"nodes", Json::array({{{"command", 0}}})}};
    target["compileGroups"][0]["includes"][0]["backtrace"] = 0;
    const auto staged = stage_generated_headers(f.source, f.build, {"configured/version.h"});
    const auto read = [&] { return read_private_configured_includes(target, f.source, f.build, staged.build_inputs); };
    const auto paths = read();
    check(paths.size() == 1 && paths.at(f.build / "configured") == f.source / "configured",
          "Private configured include did not retain the target-local mirror");
    target["interfaceIncludes"].push_back({{"path", (f.source / "configured").string()}});
    rejects(read, "must not overlap");
    target["interfaceIncludes"].erase(1);
    target["backtraceGraph"]["commands"][0] = "target_link_libraries";
    rejects(read, "direct target_include_directories");
    target["backtraceGraph"]["commands"][0] = "target_include_directories";
    fs::remove(f.source / "configured/version.h");
    create_file(f.source / "configured/version.h", "#define VERSION 99\n");
    rejects(read, "differs from its staged mirror");
}
void default_private_configured_graph() {
    DefaultFixture f;
    // The configured includes are implementation-private; only their ordinary
    // source include directories propagate over the PRIVATE source links.
    f.targets.at("Left").at("interfaceIncludes").erase(1);
    f.targets.at("Right").at("interfaceIncludes").erase(1);
    const auto private_link = [&](const std::string &from, const std::string &to) {
        auto &target = f.targets.at(from);
        target["backtraceGraph"] = {{"commands", Json::array({"target_link_libraries"})},
                                    {"nodes", Json::array({{{"command", 0}}})}};
        const Json edge = {{"id", to + "-id"}, {"backtrace", 0}};
        for (const auto *key : {"linkLibraries", "compileDependencies", "interfaceLinkLibraries", "dependencies"})
            target[key] = Json::array({edge});
    };
    private_link("Plain", "Left");
    private_link("Left", "Right");
    f.targets.at("Plain")["dependencies"].push_back({{"id", "Right-id"}, {"backtrace", 0}});
    f.options.product_targets = {"Plain"};
    auto plan = f.plan();
    check(plan && plan->by_target.size() == 2 && plan->generated == Strings{"left/include/configured.h", "right/include/configured.h"},
          "Nested PRIVATE configured headers were not selected through proven source links");
    f.targets.at("Plain")["interfaceCompileDependencies"] = Json::array({{{"id", "Left-id"}, {"backtrace", 0}}});
    check(!f.plan(), "PUBLIC generated dependency accepted by PRIVATE inference");
    f.targets.at("Plain").erase("interfaceCompileDependencies");
    f.targets.at("Plain")["dependencies"].push_back({{"id", "Unknown-id"}, {"backtrace", 0}});
    check(!f.plan(), "Unproven transitive dependency accepted");
    f.targets.at("Plain")["dependencies"].erase(2);
    private_link("Right", "Plain");
    check(!f.plan(), "Cyclic private graph accepted");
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
        else if (name == "root_configure_trace_headers") root_configure_trace_headers();
        else if (name == "default_root_trace_requires_single_owner") default_root_trace_requires_single_owner();
        else if (name == "default_independent_products") default_independent_products();
        else if (name == "rejects_cross_product_configured_headers") rejects_cross_product_configured_headers();
        else if (name == "default_public_configured_graph") default_public_configured_graph();
        else if (name == "exact_private_configured_include_proof") exact_private_configured_include_proof();
        else if (name == "default_private_configured_graph") default_private_configured_graph();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
