#include "configured_headers.hpp"
#include "configured_input_plan.hpp"
#include "configured_sources.hpp"
#include "installed_headers.hpp"
#include "installed_header_layout.hpp"
#include "installed_trace_layout.hpp"
#include "installed_header_graph.hpp"
#include "installed_split_metadata.hpp"
#include "installed_source_list.hpp"
#include "installed_threads_probe.hpp"
#include "installed_split_trace.hpp"
#include "installed_namespaced_layout.hpp"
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
    auto inferred = plan_prebuilt_headers(f.source, {"generate=configured/version.h"}, {}, true);
    check(inferred.inferred_configured_headers == std::set<fs::path>{f.source / "configured/version.h"} &&
          inferred.pending_configured_headers == inferred.inferred_configured_headers,
          "Explicit prebuilt mapping did not defer the missing configure input");
    rejects([&] { plan_prebuilt_headers(f.source, {"generate=../version.h"}, {}, true); }, "must already exist");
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
void bounded_configure_script_discovery() {
    Fixture f;
    create_file(f.source / "CMakeLists.txt", "add_subdirectory(src)\n");
    fs::create_directories(f.source / "src/lib/deeper");
    create_file(f.source / "include/CMakeLists.txt", "# include inputs\n");
    create_file(f.source / "src/CMakeLists.txt", "add_subdirectory(lib)\n");
    create_file(f.source / "src/lib/CMakeLists.txt", "configure_file(input.h.in config.h)\n");
    create_file(f.source / "src/lib/deeper/CMakeLists.txt", "configure_file(other.h.in other.h)\n");
    fs::create_directories(f.base / "outside");
    create_file(f.base / "outside/CMakeLists.txt", "configure_file(outside.h.in out.h)\n");
    fs::create_directory_symlink(f.base / "outside", f.source / "symlinked");
    fs::create_directories(f.source / "linked_file");
    fs::create_symlink(f.base / "outside/CMakeLists.txt", f.source / "linked_file/CMakeLists.txt");
    const std::vector<fs::path> expected{
        f.source / "include/CMakeLists.txt", f.source / "src/CMakeLists.txt", f.source / "src/lib/CMakeLists.txt"};
    check(local_configure_scripts(f.source) == expected, "Configure script collection escaped bounded canonical child/grandchild paths");
    check(may_trace_root_configured_headers(f.source), "Grandchild configure_file trace collection hint lost");
    for (int i = 0; i < 33; ++i) {
        const auto dir = f.source / ("child_" + std::to_string(i));
        fs::create_directories(dir);
        create_file(dir / "CMakeLists.txt", "# not an evaluated script\n");
    }
    check(local_configure_scripts(f.source).empty(), "Unbounded direct child trace collection accepted");
    check(!may_trace_root_configured_headers(f.source), "Trace hint should not inspect unbounded child set");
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

void configured_input_planning() {
    DefaultFixture f;
    const auto reply = f.build / ".cmake/api/v1/reply";
    fs::create_directories(reply);
    for (const auto &[name, target] : f.targets)
        create_file(reply / (name + ".json"), target.dump());
    const Json model{{"version", {{"major", 2}, {"minor", 12}}},
                     {"configurations", Json::array({f.configuration})}};
    create_file(reply / "codemodel.json", model.dump());
    const Json index{{"reply", {{"codemodel-v2", {{"jsonFile", "codemodel.json"}}}}}};
    create_file(reply / "index-fixture.json", index.dump());
    const auto auxiliary = f.source / "SwiftPMHeaders";
    auto options = f.options;
    const auto plan = [&] (bool eligible) {
        return plan_configured_inputs(options, f.source, f.source, f.build, auxiliary, eligible, false);
    };
    auto result = plan(false);
    check(result.by_target.empty() && options.generated_headers.empty() && options.multiple_products,
          "Ineligible inference changed selected mode");
    result = plan(true);
    check(result.by_target.size() == 2 &&
          options.generated_headers == Strings{"left/include/configured.h", "right/include/configured.h"} &&
          options.multiple_products && !result.public_graph && result.export_directory.empty() &&
          result.package_name.empty(), "Configured graph did not preserve explicit product mode");
    check(!exists_any(auxiliary) && !exists_any(f.source / "left/include/configured.h"),
          "Input planning wrote staged files");
    options = f.options;
    fs::remove(reply / "index-fixture.json");
    result = plan(true);
    check(result.by_target.empty() && options.generated_headers.empty() && options.multiple_products,
          "Unproven metadata did not preserve options");
    options.auto_configured_headers = true;
    rejects([&] { plan(false); }, "Missing CMake File API index");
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
void subdirectory_configured_install_proof() {
    Fixture f;
    const auto lib = f.source / "lib";
    fs::create_directory(lib);
    create_file(lib / "api.c", "int answer(void) { return 42; }\n");
    create_file(lib / "api.h", "int answer(void);\n");
    create_file(f.build / "config.h", "#define CONFIGURED 42\n");
    // Remove the unused default fixture header to model the exact build root.
    fs::remove_all(f.build / "configured");
    const auto includes = Json::array({{{"path", f.build.string()}}, {{"path", lib.string()}}});
    Json target = {{"interfaceIncludes", includes},
                   {"sources", Json::array({{{"path", "lib/api.c"}, {"compileGroupIndex", 0}}})}};
    const Json headers = Json::array({"lib/api.h", (f.build / "config.h").string()});
    const auto infer = [&] {
        return infer_subdirectory_configured_install_headers(target, headers, includes, f.source, f.build, {});
    };
    const auto valid = infer();
    check(valid && valid->generated == Strings{"config.h"} &&
          valid->exported == Strings{"config.h", "lib/api.h"}, "Exact subdirectory header set not recovered");
    create_file(f.source / "other.c", "int other(void) { return 0; }\n");
    target["sources"].push_back({{"path", "other.c"}, {"compileGroupIndex", 0}});
    check(!infer(), "Unowned compiled source accepted");
    target["sources"].erase(1);
    target["interfaceIncludes"][1]["isSystem"] = true;
    check(!infer(), "System public root accepted");
    target["interfaceIncludes"][1].erase("isSystem");
    create_file(f.build / "unlisted.h", "#define OTHER 0\n");
    check(!infer(), "Unlisted build header accepted");
}

void auxiliary_install_trace_proof() {
    Fixture f;
    const auto script = f.source / "CMakeLists.txt";
    const auto trace = f.build / "cmake2spm-configure-trace.jsonl";
    create_file(script, "# root configure\n");
    create_file(f.build / "CMakeCache.txt", "# cache\n");
    create_file(f.source / "Changes", "Documentation\n");
    const auto doc = f.build / "changelog";
    create_file(doc, "Documentation\n");
    fs::create_directory(f.build / "cmake");
    const auto installed = f.build / "cmake/Config.cmake";
    const auto exported = f.build / "cmake/Targets.cmake";
    create_file(installed, "# install metadata\n");
    create_file(exported, "# build metadata\n");
    const auto cpack = f.build / "CPackConfig.cmake";
    create_file(cpack, "# CPack\n");
    const auto record = [&](const char *cmd, const Json &args) {
        return Json{{"cmd",cmd},{"args",args},{"file",script.string()},{"frame",1},{"global_frame",1}};
    };
    const auto copy = record("configure_file", Json::array({"Changes","changelog","COPYONLY"}));
    const auto export_target = record("export", Json::array({"TARGETS","API","FILE","cmake/Targets.cmake"}));
    const auto include = record("include", Json::array({"CPack"}));
    const auto write = [&](const std::vector<Json> &records) {
        fs::remove(trace);
        std::string lines = "{\"version\":{\"major\":1}}\n";
        for (const auto &item : records) lines += item.dump() + "\n";
        create_file(trace, lines);
    };
    const auto infer = [&] {
        return infer_installed_auxiliary_metadata(f.source, f.build, "API", {doc}, {installed});
    };
    write({copy, export_target, include});
    check(infer() == std::set<fs::path>{doc, exported, cpack}, "Exact auxiliary configure metadata not proved");
    write({copy, record("export", Json::array({"TARGETS","Other","FILE","cmake/Targets.cmake"}))});
    check(infer() == std::set<fs::path>{doc}, "Unrelated export or CPack file accepted");
    write({copy, copy, export_target});
    check(infer().empty(), "Duplicate documentation producer accepted");
    write({copy, export_target, include});
    fs::remove(doc); create_file(doc, "Changed documentation\n");
    check(infer().empty(), "Nonidentical documentation copy accepted");
    fs::remove(doc); create_file(doc, "Documentation\n");
    write({copy, export_target, record("set", Json::array({"CMAKE_MODULE_PATH","other"}))});
    check(infer().empty(), "Custom CMake module search accepted");
    write({copy, export_target, include});
    fs::remove(exported); fs::create_symlink(installed, exported);
    check(infer().empty(), "Symlinked build export accepted");
}

void private_root_install_trace_proof() {
    Fixture f;
    fs::remove_all(f.build / "configured");
    const auto src = f.source / "src";
    fs::create_directory(src);
    create_file(f.source / "CMakeLists.txt", "# configure\n");
    create_file(src / "api.c", "int answer(void) { return 42; }\n");
    create_file(src / "api.h", "int answer(void);\n");
    create_file(src / "config.h.in", "#define CONFIGURED 42\n");
    create_file(src / "private.h.in", "#define PRIVATE 1\n");
    create_file(f.build / "config.h", "#define CONFIGURED 42\n");
    create_file(f.build / "private.h", "#define PRIVATE 1\n");
    create_file(f.build / "CMakeCache.txt", "# cache\n");
    Json entry = {{"id","API"}};
    Json configuration = {{"directories",Json::array({Json::object()})}, {"targets",Json::array({entry})}};
    Json target = {{"paths",{{"source","."},{"build","."}}},
        {"compileGroups",Json::array({{{"language","C"},{"includes",Json::array({
            {{"path",f.build.string()}},{{"path",src.string()}}})}}})},
        {"sources",Json::array({{{"path","src/api.c"},{"compileGroupIndex",0}}})}};
    const Json headers = Json::array({"src/api.h",(f.build / "config.h").string()});
    const auto trace = f.build / "cmake2spm-configure-trace.jsonl";
    const auto record = [&](const char *cmd, const Json &args) {
        return Json{{"cmd",cmd},{"args",args},{"file",(f.source / "CMakeLists.txt").string()},{"frame",1},{"global_frame",1}};
    };
    const auto public_config = record("configure_file",Json::array({"src/config.h.in","config.h"}));
    const auto private_config = record("configure_file",Json::array({"src/private.h.in","private.h"}));
    const auto write = [&](const std::vector<Json> &records) {
        fs::remove(trace);
        std::string lines = "{\"version\":{\"major\":1}}\n";
        for (const auto &item : records) lines += item.dump() + "\n";
        create_file(trace, lines);
    };
    const auto infer = [&] {
        return infer_private_root_install_headers(configuration,entry,target,headers,f.source,f.build,{},f.build);
    };
    write({public_config, private_config});
    const auto valid = infer();
    check(valid && valid->generated == Strings{"config.h","private.h"} &&
          valid->exported == Strings{"config.h","src/api.h"}, "Private generated header was not isolated");
    write({public_config});
    check(!infer(), "Untraced private generated header accepted");
    write({public_config,private_config,private_config});
    check(!infer(), "Duplicate configured private header accepted");
    write({public_config,private_config,record("execute_process",Json::array({"COMMAND","tool"}))});
    check(!infer(), "Opaque generator accepted");
    write({public_config,private_config});
    create_file(f.build / "unknown.h", "#define UNKNOWN 1\n");
    check(!infer(), "Unknown generated input accepted");
    fs::remove(f.build / "unknown.h");
    target["interfaceIncludes"] = target["compileGroups"][0]["includes"];
    check(!infer(), "Interface-bearing target accepted by private-only proof");
}

void namespaced_install_headers_proof() {
    TempDirectory temporary;
    const auto base = fs::canonical(temporary.path), root = base / "source", build = base / "build";
    fs::create_directories(root / "include/API");
    fs::create_directories(build / "API");
    create_file(root / "CMakeLists.txt", "# fixture");
    create_file(root / "api.c", "int value(void) { return 42; }");
    create_file(root / "include/API/api.h", "int value(void);");
    create_file(root / "include/API/version.h.in", "#define VERSION 1");
    create_file(root / "config.h.cmake.in", "#define PRIVATE 2");
    create_file(build / "API/version.h", "#define VERSION 1");
    create_file(build / "config.h", "#define PRIVATE 2");
    create_file(build / "CMakeCache.txt", "# fixture");
    const Json entry{{"id","API-id"}};
    Json configuration{{"targets",Json::array({entry})},{"directories",Json::array({{{"source","."},{"build","."}}})}};
    const auto includes = Json::array({{{"path",(root / "include").generic_string()}},{{"path",build.generic_string()}}});
    Json target{{"name","API"},{"paths",{{"source","."},{"build","."}}},{"interfaceIncludes",includes},
        {"compileGroups",Json::array({{{"language","C"},{"includes",includes}}})},
        {"sources",Json::array({{{"path","api.c"},{"compileGroupIndex",0}},{{"path","include/API/api.h"}}})}};
    const Json directory{
        {"backtraceGraph",{{"commands",Json::array({"install"})},{"files",Json::array({"CMakeLists.txt"})},
                           {"nodes",Json::array({{{"command",0},{"file",0},{"line",1}}})}}},
        {"installers",Json::array({{{"type","target"},{"targetId","API-id"},{"targetIndex",0},{"destination","lib"},{"backtrace",0}},
                                  {{"type","file"},{"destination","include/SDK/API"},{"backtrace",0}}})}};
    auto headers = Json::array({"include/API/api.h",(build / "API/version.h").generic_string()});
    auto record = [&](const char *input, const fs::path &output) {
        return Json{{"file",(root / "CMakeLists.txt").generic_string()},{"frame",1},{"global_frame",1},
                    {"cmd","configure_file"},{"args",Json::array({input,output.generic_string()})}};
    };
    create_file(build / "cmake2spm-configure-trace.jsonl", "{\"version\":{\"major\":1}}\n" +
        record("include/API/version.h.in", "API/version.h").dump() + "\n" +
        record("config.h.cmake.in", "config.h").dump() + "\n");
    const auto plan = [&](const fs::path &destination = "include/SDK/API", bool threads = false) {
        return infer_namespaced_installed_headers(configuration,entry,target,directory,headers,destination,root,build,false,threads);
    };
    const auto valid = plan();
    check(valid && valid->generated == Strings{"API/version.h","config.h"} &&
          valid->exported == Strings{"API/version.h=API/version.h","include/API/api.h=API/api.h"},
          "Exact namespaced public and private generated inputs rejected");
    check(!plan("include/SDK/Other"), "Mismatched installed namespace accepted");
    headers.push_back((build / "config.h").generic_string());
    check(!plan(), "Private root header exported");
    headers.erase(2);
    create_file(build / "unproven.h", "#define OTHER 1");
    check(!plan(), "Unknown generated header accepted");
    fs::remove(build / "unproven.h");
    // The outer native dependency verifier owns the proof of the actual
    // imported target. Independently exercise exact namespaced trace shape.
    configuration["abstractTargets"] = Json::array({{{"name","Threads::Threads"}}});
    target["linkLibraries"] = Json::array({{{"fragment","m"}},{{"id","threads"}}});
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    const auto command = [&](const char *cmd, Json args) {
        return Json{{"file",(root / "CMakeLists.txt").generic_string()},{"frame",1},{"global_frame",1},
                    {"cmd",cmd},{"args",args}};
    };
    const auto find = command("find_package",Json::array({"Threads","REQUIRED"}));
    const auto check_threads = command("list",Json::array({"APPEND","CMAKE_REQUIRED_LIBRARIES","Threads::Threads"}));
    const auto link = command("target_link_libraries",Json::array({"API","PRIVATE","Threads::Threads"}));
    const auto math = command("target_link_libraries",Json::array({"API","PRIVATE","m"}));
    const auto write_trace = [&](const std::vector<Json> &records) {
        fs::remove(trace);
        std::string lines = "{\"version\":{\"major\":1}}\n";
        for (const auto &item : records) lines += item.dump() + "\n";
        lines += record("include/API/version.h.in","API/version.h").dump() + "\n";
        lines += record("config.h.cmake.in","config.h").dump() + "\n";
        create_file(trace,lines);
    };
    write_trace({find,check_threads,math,link});
    check(plan("include/SDK/API",true).has_value(),"Proven Threads namespace trace rejected");
    check(!plan(),"Imported Threads without proof accepted");
    write_trace({find,check_threads,math,find,link});
    check(!plan("include/SDK/API",true),"Duplicate Threads package lookup accepted");
    write_trace({find,check_threads,math});
    check(!plan("include/SDK/API",true),"Missing Threads link trace accepted");
    write_trace({find,command("list",Json::array({"APPEND","CMAKE_REQUIRED_LIBRARIES","Other"})),math,link});
    check(!plan("include/SDK/API",true),"Unproven required-library trace accepted");
    write_trace({find,check_threads,math,link});
    fs::create_directories(root / "API");
    create_file(root / "API/version.h", "shadow");
    check(!plan("include/SDK/API",true), "Existing generated source path accepted");
}

void local_configure_module_proof() {
    TempDirectory temporary;
    const auto base = fs::canonical(temporary.path), root = base / "source", build = base / "build";
    for (const auto &dir : {root / "include", root / "src/lib", root / "cmake", build})
        fs::create_directories(dir);
    const auto top = root / "CMakeLists.txt", header = root / "include/CMakeLists.txt",
               subtree = root / "src/CMakeLists.txt", library = root / "src/lib/CMakeLists.txt",
               module = root / "cmake/Warnings.cmake";
    for (const auto &file : {top, header, subtree, library, module})
        create_file(file, "# fixture");
    create_file(root / "include/api.h.cmake", "#define PUBLIC_VALUE 1");
    create_file(root / "src/lib/private.h.cmake", "#define PRIVATE_VALUE 2");
    create_file(root / "src/lib/api.c", "int api(void) { return 3; }");
    create_file(build / "api.h", "#define PUBLIC_VALUE 1");
    create_file(build / "private.h", "#define PRIVATE_VALUE 2");
    create_file(build / "CMakeCache.txt", "# fixture");
    const auto trace = build / "cmake2spm-configure-trace.jsonl";
    const auto record = [](const fs::path &file, int frame, int global, const char *cmd, Json args) {
        return Json{{"file",file.generic_string()},{"frame",frame},{"global_frame",global},{"cmd",cmd},{"args",args}};
    };
    std::vector<Json> records{
        record(top,1,1,"project",Json::array({"Fixture","LANGUAGES","C"})),
        record(top,1,1,"list",Json::array({"APPEND","CMAKE_MODULE_PATH",(root / "cmake").generic_string()})),
        record(top,1,1,"include",Json::array({"Warnings"})),
        record(module,2,2,"set",Json::array({"CMAKE_C_FLAGS","-Wall"})),
        record(top,1,1,"add_subdirectory",Json::array({"include"})),
        record(header,1,2,"configure_file",Json::array({"api.h.cmake",(build / "api.h").generic_string()})),
        record(top,1,1,"add_subdirectory",Json::array({"src"})),
        record(subtree,1,2,"add_subdirectory",Json::array({"lib"})),
        record(library,1,3,"configure_file",Json::array({"private.h.cmake",(build / "private.h").generic_string()}))
    };
    const auto prove = [&] {
        std::string contents = "{\"version\":{\"major\":1}}\n";
        for (const auto &entry : records) contents += entry.dump() + "\n";
        fs::remove(trace);
        create_file(trace, contents);
        return verify_split_configure_outputs(root, build, {{".",0},{"include",1},{"src",1},{"src/lib",2}},
            "include", "src/lib", {}, {}, {root / "src/lib/api.c"}, false, "Fixture");
    };
    const auto verified = prove();
    check(verified && verified->headers.size() == 2, "Direct bounded compiler-check module rejected");
    records[3] = record(module,2,2,"file",Json::array({"WRITE",(build / "api.h").generic_string(),"bad"}));
    check(!prove(), "Module write accepted");
    records[3] = record(module,2,2,"set",Json::array({"CMAKE_MODULE_PATH","/unknown"}));
    check(!prove(), "Module path replacement accepted");
    records[3] = record(module,2,2,"set",Json::array({"CMAKE_C_FLAGS","-Wall"}));
    create_file(root / "cmake/FindThreads.cmake", "# shadow");
    check(!prove(), "Shadowed built-in module accepted");
    fs::remove(root / "cmake/FindThreads.cmake");
    records[2] = record(top,1,1,"include",Json::array({"Untraced"}));
    check(!prove(), "Unproven local module accepted");
}

void unused_threads_probe_proof() {
    TempDirectory temporary;
    const auto base = fs::canonical(temporary.path), root = base / "source", build = base / "build",
               cmake = base / "cmake", reply = build / ".cmake/api/v1/reply";
    fs::create_directories(root);
    fs::create_directories(cmake / "Modules");
    fs::create_directories(reply);
    create_file(root / "CMakeLists.txt", "find_package(Threads REQUIRED)");
    create_file(cmake / "Modules/FindThreads.cmake", "# fixture");
    create_file(build / "CMakeCache.txt", "CMAKE_ROOT:INTERNAL=" + cmake.generic_string() + "\n");
    const Json entry{{"id","Threads-id"},{"name","Threads::Threads"},{"directoryIndex",0},
                     {"projectIndex",0},{"jsonFile","threads.json"}};
    const Json owner{{"id","Owner-id"}};
    auto configuration = Json{
        {"targets",Json::array({{{"id","Owner-id"},{"projectIndex",0}}})},
        {"directories",Json::array({{{"source","."},{"build","."},{"abstractTargetIndexes",Json::array({0})}}})},
        {"abstractTargets",Json::array({entry})}};
    auto imported = Json{
        {"id","Threads-id"},{"name","Threads::Threads"},{"type","INTERFACE_LIBRARY"},{"abstract",true},
        {"imported",true},{"local",true},{"paths",{{"source","."},{"build","."}}},{"sources",Json::array()},
        {"backtrace",3},{"backtraceGraph",{{"commands",Json::array({"find_package","add_library"})},
          {"files",Json::array({"CMakeLists.txt",(cmake / "Modules/FindThreads.cmake").generic_string()})},
          {"nodes",Json::array({{{"file",0}},{{"file",0},{"command",0},{"line",1},{"parent",0}},
                                 {{"file",1},{"parent",1}},{{"file",1},{"command",1},{"line",2},{"parent",2}}})}}}};
    const auto prove = [&] {
        fs::remove(reply / "threads.json");
        create_file(reply / "threads.json", imported.dump());
        return verify_unused_threads_probe(configuration, owner, reply, root, build);
    };
    check(prove(), "Native empty unused Threads probe rejected");
    auto linked = owner;
    linked["linkLibraries"] = Json::array({{{"id","Threads-id"}}});
    check(!verify_unused_threads_probe(configuration, linked, reply, root, build), "Linked Threads target ignored");
    imported["interfaceLinkLibraries"] = Json::array({{{"fragment","pthread"}}});
    check(!prove(), "Imported Threads with a usage requirement ignored");
    imported.erase("interfaceLinkLibraries");
    imported["backtraceGraph"]["files"][1] = (root / "FindThreads.cmake").generic_string();
    check(!prove(), "Project-local Threads substitute accepted");
    imported["backtraceGraph"]["files"][1] = (cmake / "Modules/FindThreads.cmake").generic_string();
    imported["backtraceGraph"]["commands"][0] = "include";
    check(!prove(), "Unproven find_package ignored");
}

void generated_source_list_proof() {
    TempDirectory temporary;
    const auto base = fs::canonical(temporary.path), source = base / "source";
    fs::create_directories(source / "nested");
    create_file(source / "api.c", "int api(void) { return 42; }");
    create_file(source / "nested/extra.c", "int extra(void) { return 1; }");
    create_file(source / "private.h", "#define PRIVATE 1");
    const std::set<fs::path> sources{source / "api.c", source / "nested/extra.c"};
    const fs::path script = base / "sources.cmake";
    const auto verify = [&](const std::string &text, const std::optional<std::string> &actual = {}) {
        fs::remove(script);
        create_file(script, actual.value_or(text));
        return verify_generated_source_list(script, text, source, sources);
    };
    const std::string valid = "# generated\nSET(CSOURCES api.c\n nested/extra.c)\nset(HHEADERS private.h)\n";
    check(verify(valid), "Literal source list matching File API rejected");
    check(!verify(valid, valid + "# edited"), "Changed generated script accepted");
    check(!verify("set(CSOURCES api.c)"), "Incomplete source list accepted");
    check(!verify("set(CSOURCES api.c nested/extra.c api.c)"), "Duplicate source accepted");
    check(!verify("set(CSOURCES api.c nested/../nested/extra.c)"), "Noncanonical source path accepted");
    check(!verify("set(CSOURCES api.c ${EXTRA})"), "Unverified variable expansion accepted");
    check(!verify(valid + "message(FATAL_ERROR bad)"), "Executable generated script accepted");
    check(!verify("set(CMAKE_C_FLAGS api.c nested/extra.c)"), "Compiler control variable accepted");
    check(!verify("set(CSOURCES api.c nested/extra.c private.h)"), "Mixed source/header list accepted");
    check(!verify("set(CSOURCES api.c nested/extra.c)\nset(HEADERS ../outside.h)"), "External header accepted");
}

void split_install_metadata_proof() {
    TempDirectory temporary;
    const auto root = fs::canonical(temporary.path) / "src", build = fs::canonical(temporary.path) / "build";
    fs::create_directories(root / "docs");
    fs::create_directories(build);
    create_file(root / "docs/api.3", "manual");
    create_file(build / "TestConfig.cmake", "# config");
    create_file(build / "test.pc", "Name: test");
    create_file(build / "private.h", "#define PRIVATE 1");
    const Json entry{{"id","Test-id"}};
    SplitInstallMetadata evidence;
    auto config = Json{{"type","file"},{"destination","lib/cmake/Test"},
                       {"paths",Json::array({(build / "TestConfig.cmake").string()})}};
    auto pc = Json{{"type","file"},{"destination","lib/pkgconfig"},
                   {"paths",Json::array({(build / "test.pc").string()})}};
    auto exported = Json{{"type","export"},{"destination","lib/cmake/Test"},
                         {"paths",Json::array({"CMakeFiles/Export/abc/TestTargets.cmake"})},
                         {"exportTargets",Json::array({{{"id","Test-id"},{"index",0}}})}};
    auto docs = Json{{"type","file"},{"destination","share/man/man3"},{"paths",Json::array({"docs/api.3"})}};
    const auto collect = [&](const Json &installer, const fs::path &directory = ".") {
        return collect_split_install_metadata(evidence, installer, entry, directory, root, build);
    };
    check(collect(config) && collect(pc) && collect(exported) && collect(docs, "docs"),
          "Exact package configuration and manpage metadata rejected");
    check(evidence.configured_files == std::set<fs::path>{build / "TestConfig.cmake", build / "test.pc"} &&
          evidence.export_seen, "Unexpected files added as build metadata");
    check(!collect(config) && !collect(exported), "Duplicate package metadata accepted");
    config["paths"] = Json::array({(build / "private.h").string()});
    check(!collect(config), "Configured header accepted as package metadata");
    pc["destination"] = "/absolute/pkgconfig";
    check(!collect(pc), "Absolute metadata installation accepted");
    exported["exportTargets"][0]["id"] = "Other-id";
    evidence.export_seen = false;
    check(!collect(exported), "Unrelated target export accepted");
    check(!collect(docs, "other"), "Manual page from unrelated directory accepted");
    docs["destination"] = "share/man/man1";
    check(!collect(docs, "docs"), "Manual page with mismatched section accepted");
}

void installed_header_layout_proof() {
    TempDirectory tmp;
    const auto base = fs::canonical(tmp.path), root = base / "source", build = base / "build";
    const auto reply = build / ".cmake/api/v1/reply";
    fs::create_directories(root);
    fs::create_directories(reply);
    create_file(root / "api.c", "int value(void) { return 42; }\n");
    create_file(root / "api.h", "int value(void);\n");
    create_file(build / "export.h", "#define API_EXPORT\n");
    create_file(build / "CMakeCache.txt", "# metadata\n");
    const Json entry = {{"id", "API-id"}, {"name", "API"}, {"directoryIndex", 0}, {"jsonFile", "target.json"}};
    auto target = Json{
        {"id", "API-id"}, {"name", "API"}, {"type", "STATIC_LIBRARY"}, {"paths", {{"source", "."}, {"build", "."}}},
        {"artifacts", Json::array({{{"path", "libAPI.a"}}})},
        {"install", {{"destinations", Json::array({{{"path", "lib"}}})}}},
        {"compileGroups", Json::array({{{"language", "C"}, {"includes", Json::array({{{"path", root.string()}}, {{"path", build.string()}}})}}})},
        {"interfaceIncludes", Json::array({{{"path", root.string()}}, {{"path", build.string()}}})},
        {"sources", Json::array({{{"path", "api.c"}, {"compileGroupIndex", 0}}})}
    };
    auto configuration = Json{
        {"targets", Json::array({entry})},
        {"directories", Json::array({{{"source", "."}, {"build", "."}, {"hasInstallRule", true},
            {"targetIndexes", Json::array({0})}, {"jsonFile", "directory.json"}}})}
    };
    auto directory = Json{
        {"paths", target.at("paths")},
        {"backtraceGraph", {{"commands", Json::array({"install"})}, {"nodes", Json::array({{{"command", 0}}})}}},
        {"installers", Json::array({
            {{"type", "target"}, {"backtrace", 0}, {"targetId", "API-id"}, {"targetIndex", 0},
             {"destination", "lib"}, {"paths", Json::array({"libAPI.a"})}},
            {{"type", "file"}, {"backtrace", 0}, {"destination", "include"},
             {"paths", Json::array({"api.h", (build / "export.h").string()})}}
        })}
    };
    const auto write = [&](const fs::path &path, const Json &json) { fs::remove(path); create_file(path, json.dump()); };
    const auto plan = [&] {
        write(reply / "directory.json", directory);
        write(reply / "target.json", target);
        return infer_installed_source_headers(configuration, entry, target, reply, root, root, build);
    };
    const auto valid = plan();
    check(valid && valid->generated == Strings{"export.h"} && valid->exported == Strings{"api.h", "export.h"},
          "Exact installed headers not recovered");
    check(!exists_any(root / "export.h"), "Read-only header inference wrote to source");
    const auto combined = directory;
    directory["installers"][1]["paths"].erase(1);
    directory["installers"].push_back({{"type", "file"}, {"backtrace", 0}, {"destination", "include"},
                                       {"paths", Json::array({(build / "export.h").string()})}});
    const auto split = plan();
    check(split && split->generated == valid->generated && split->exported == valid->exported,
          "Split installation groups did not preserve the exact header set");
    directory["installers"][2]["destination"] = "include/other";
    check(!plan(), "Different install destinations accepted");
    directory["installers"][2]["destination"] = "include";
    directory["installers"][2]["paths"].push_back("api.h");
    check(!plan(), "Duplicate header across install groups accepted");
    directory["installers"][2]["paths"].erase(1);
    directory["installers"][2]["isOptional"] = true;
    check(!plan(), "Optional install group accepted");
    directory = combined;
    directory["installers"][0]["targetId"] = "Other-id";
    check(!plan(), "Unrelated installation target accepted");
    directory["installers"][0]["targetId"] = "API-id";
    directory["installers"][1]["paths"].push_back("api.h");
    check(!plan(), "Duplicate installed header accepted");
    directory["installers"][1]["paths"].erase(2);
    create_file(build / "unlisted.inc", "/* build input */\n");
    check(!plan(), "Unlisted generated input accepted");
    fs::remove(build / "unlisted.inc");
    create_file(build / "unlisted.cmake", "# not verified metadata\n");
    check(!plan(), "Unlisted configure metadata accepted");
    fs::remove(build / "unlisted.cmake");
    fs::create_directories(build / "config");
    create_file(build / "config/APIConfig.cmake", "# package config\n");
    create_file(build / "config/APITargets.cmake", "# build tree export\n");
    directory["installers"].push_back({{"type", "file"}, {"backtrace", 0}, {"destination", "lib/cmake/API"},
                                      {"paths", Json::array({(build / "config/APIConfig.cmake").string()})}});
    directory["installers"].push_back({{"type", "export"}, {"backtrace", 0}, {"destination", "lib/cmake/API"},
        {"paths", Json::array({"CMakeFiles/Export/APITargets.cmake"})},
        {"exportTargets", Json::array({{{"id", "API-id"}, {"index", 0}}})}});
    check(plan().has_value(), "Verified build-tree package metadata rejected");
    directory["installers"][3]["exportTargets"][0]["id"] = "Other";
    check(!plan(), "Unrelated export metadata accepted");
    directory["installers"][3]["exportTargets"][0]["id"] = "API-id";
    create_file(root / "export.h", "/* source shadow */\n");
    check(!plan(), "Existing generated header destination accepted");
    fs::remove(root / "export.h");
    const auto ordinary_target = target;
    const auto ordinary_directory = directory;
    fs::create_directories(build / "include");
    fs::create_directories(build / "private_include");
    create_file(build / "include/api.h", "int value(void);\n");
    create_file(build / "include/export.h", "#define API_EXPORT\n");
    create_file(build / "private_include/private.h", "#define PRIVATE 1\n");
    target.erase("interfaceIncludes");
    target["compileGroups"][0]["includes"] = Json::array({
        {{"path", (build / "include").string()}}, {{"path", (build / "private_include").string()}}});
    target["sources"].push_back({{"path", "api.h"}});
    target["sources"].push_back({{"path", (build / "include/export.h").string()}});
    target["sources"].push_back({{"path", (build / "private_include/private.h").string()}});
    directory["installers"][1]["paths"][1] = (build / "include/export.h").string();
    const auto mirrored = plan();
    check(mirrored && mirrored->generated == Strings{"include/api.h", "include/export.h", "private_include/private.h"} &&
          mirrored->exported == Strings{"api.h", "include/export.h"}, "Verified missing-interface install layout rejected");
    fs::remove(build / "include/api.h");
    create_file(build / "include/api.h", "int changed(void);\n");
    check(!plan(), "Nonidentical public header copy accepted");
    fs::remove(build / "include/api.h");
    create_file(build / "include/api.h", "int value(void);\n");
    create_file(build / "private_include/unlisted.h", "/* unlisted */\n");
    check(!plan(), "Unlisted private header accepted");
    fs::remove(build / "private_include/unlisted.h");
    fs::create_directories(root / "include");
    check(!plan(), "Existing stage include directory accepted");
    fs::remove(root / "include");
    target["sources"].erase(3);
    check(!plan(), "Unlisted private configure header accepted");
    target = ordinary_target;
    directory = ordinary_directory;
    fs::remove_all(build / "include");
    fs::remove_all(build / "private_include");
    // Source-only C libraries may have no public CMake include directory,
    // while an absolute install destination still identifies the API.
    const auto prior_target = target, prior_directory = directory;
    target["install"]["prefix"] = {{"path", "/usr/local"}};
    target.erase("interfaceIncludes");
    target["compileGroups"][0].erase("includes");
    target["sources"].push_back({{"path", "api.h"}});
    directory["installers"][1]["paths"] = Json::array({"api.h"});
    directory["installers"][1]["destination"] = "/usr/local/include/api";
    const auto source_only = plan();
    check(source_only && source_only->generated.empty() && source_only->exported == Strings{"api.h"},
          "Explicit installed source-only header was not recovered");
    target["backtraceGraph"] = {{"commands", Json::array({"target_link_libraries"})}, {"nodes", Json::array({{{"command", 0}}})}};
    target["linkLibraries"] = Json::array({{{"fragment", "m"}, {"backtrace", 0}}});
    target["interfaceLinkLibraries"] = target["linkLibraries"];
    check(plan().has_value(), "Exact native math linkage and explicit installed header rejected");
    target["linkLibraries"][0]["fragment"] = "unknown";
    check(!plan(), "Unproven source-only link accepted");
    target.erase("linkLibraries");
    target.erase("interfaceLinkLibraries");
    directory["installers"][1]["destination"] = "/usr/local-sibling/include/api";
    check(!plan(), "Out-of-prefix header installation accepted");
    directory["installers"][1]["destination"] = "/usr/local/include/api";
    target["sources"].erase(1);
    check(!plan(), "Unlisted installed source-only header accepted");
    target = prior_target;
    directory = prior_directory;
    // An installed C++ header in a package-root interface include path has
    // no direct SwiftPM publicHeadersPath representation without staging.
    const auto before_cpp_target = target, before_cpp_directory = directory;
    create_file(root / "api.cpp", "int value() { return 42; }\n");
    create_file(root / "api.hpp", "int value();\n");
    target["compileGroups"] = Json::array({{{"language", "CXX"}, {"includes", Json::array({{{"path", root.string()}}})}}});
    target["interfaceIncludes"] = target["compileGroups"][0]["includes"];
    target["sources"] = Json::array({{{"path", "api.cpp"}, {"compileGroupIndex", 0}}, {{"path", "api.hpp"}}});
    directory["installers"][1]["paths"] = Json::array({"api.hpp"});
    const auto cpp_root = plan();
    check(cpp_root && cpp_root->generated.empty() && cpp_root->exported == Strings{"api.hpp"},
          "Installed C++ package-root public header not recovered");
    target["interfaceIncludes"].push_back({{"path", build.string()}});
    check(!plan(), "Unproven additional C++ interface include accepted");
    target["interfaceIncludes"].erase(1);
    target["sources"][0]["path"] = "api.c";
    check(!plan(), "C source in C++-only installed layout accepted");
    target["sources"][0]["path"] = "api.cpp";
    target["sources"].erase(1);
    check(!plan(), "Unlisted installed C++ header accepted");
    fs::create_directories(root / "namespaced");
    create_file(root / "namespaced/api.cpp", "int value() { return 42; }\n");
    create_file(root / "namespaced/api.hpp", "int value();\n");
    target["sources"] = Json::array({{{"path", "namespaced/api.cpp"}, {"compileGroupIndex", 0}},
                                     {{"path", "namespaced/api.hpp"}}});
    directory["installers"][1]["paths"] = Json::array({"namespaced/api.hpp"});
    directory["installers"][1]["destination"] = "include/namespaced";
    const auto namespaced = plan();
    check(namespaced && namespaced->exported == Strings{"namespaced/api.hpp=namespaced/api.hpp"},
          "Namespaced installed C++ header path not preserved");
    directory["installers"][1]["destination"] = "include/different";
    check(!plan(), "CMake install path mismatches evaluated source include path");
    target = before_cpp_target;
    directory = before_cpp_directory;
    // A nested CMake project can install a strict public subset of a sibling
    // implementation directory without making the private headers public.
    const auto nested_target = target, nested_directory = directory;
    const auto nested = root / "build" / "cmake";
    fs::create_directories(nested);
    fs::create_directories(root / "lib");
    create_file(root / "lib/api.c", "int value(void) { return 42; }\n");
    create_file(root / "lib/api.h", "int value(void);\n");
    create_file(root / "lib/private.h", "#define INTERNAL_VALUE 42\n");
    target["sources"] = Json::array({{{"path", (root / "lib/api.c").string()}, {"compileGroupIndex", 0}}});
    target["interfaceIncludes"] = Json::array({{{"path", (nested / "../../lib").string()}}});
    target["compileGroups"][0]["includes"] = target["interfaceIncludes"];
    directory["installers"][1]["paths"] = Json::array({"../../lib/api.h"});
    const auto nested_plan = [&] {
        write(reply / "directory.json", directory);
        write(reply / "target.json", target);
        return infer_installed_source_headers(configuration, entry, target, reply, root, nested, build);
    };
    const auto nested_result = nested_plan();
    check(nested_result && nested_result->generated.empty() && nested_result->exported == Strings{"lib/api.h"},
          "Nested CMake install header subset was not recovered");
    create_file(root / "lib/compat.h", "#include \"api.h\"\n#include \"types.h\"\n");
    create_file(root / "lib/types.h", "#define PUBLIC_TYPE int\n");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "/*\n#include \"private.h\"\n*/\n"
                "#include <stddef.h>\n# include /* comment */ \"compat.h\"\n// #include \"private.h\"\nint value(void);\n");
    const auto closure = nested_plan();
    check(closure && closure->exported == Strings{"lib/api.h", "lib/compat.h", "lib/types.h"},
          "Nested installed header's literal include closure missing or overbroad");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "#include \"inner/types.h\"\n");
    check(!nested_plan(), "Nested header include outside flat proven directory accepted");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "#include \"missing.h\"\n");
    check(!nested_plan(), "Missing quoted dependency accepted");
    fs::create_symlink(root / "lib/types.h", root / "lib/linked.h");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "#include \"linked.h\"\n");
    check(!nested_plan(), "Symlink dependency accepted");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "#include <private.h>\n");
    const auto angle_closure = nested_plan();
    check(angle_closure && angle_closure->exported == Strings{"lib/api.h", "lib/private.h"},
          "Proven flat angle include closure was not exported");
    fs::remove(root / "lib/api.h");
    create_file(root / "lib/api.h", "int value(void);\n");
    directory["installers"][1]["paths"].push_back("../../api.h");
    check(!nested_plan(), "Nested public header outside the proven include directory accepted");
    directory["installers"][1]["paths"].erase(1);
    fs::create_symlink(root / "lib/api.h", root / "lib/alias.h");
    directory["installers"][1]["paths"][0] = "../../lib/alias.h";
    check(!nested_plan(), "Nested symlink install header accepted");
    fs::create_directories(root / "lib/inner");
    fs::create_directory_symlink(root / "lib/inner", root / "lib/aliasdir");
    directory["installers"][1]["paths"][0] = "../../lib/aliasdir/../api.h";
    check(!nested_plan(), "Nested install traversal through normalized-away symlink accepted");
    directory["installers"][1]["paths"][0] = "../../lib/api.h";
    target["compileGroups"][0]["includes"].push_back({{"path", root.string()}});
    check(!nested_plan(), "Nested extra compile include root accepted");
    target = nested_target;
    directory = nested_directory;
    const Json other = {{"id", "Other"}, {"name", "Other"}, {"jsonFile", "other.json"}};
    configuration["targets"].push_back(other);
    configuration["directories"][0]["targetIndexes"].push_back(1);
    write(reply / "other.json", Json{{"type", "STATIC_LIBRARY"}});
    check(!plan(), "Ambiguous installed library ownership accepted");
}
void installed_header_graph_proof() {
    TempDirectory tmp;
    const auto base = fs::canonical(tmp.path), root = base / "source", reply = base / "reply";
    fs::create_directories(root);
    fs::create_directories(reply);
    for (const auto *name : {"A", "B"}) {
        create_file(root / (std::string(name) + ".c"), "int value(void);\n");
        create_file(root / (std::string(name) + ".h"), "int value(void);\n");
    }
    const Json paths = {{"source", "."}, {"build", "."}};
    const Json trace = {{"commands", Json::array({"install", "target_link_libraries"})},
        {"nodes", Json::array({{{"command", 0}}, {{"command", 1}}})}};
    Json configuration = {{"targets", Json::array()}, {"directories", Json::array({
        {{"source", "."}, {"build", "."}, {"hasInstallRule", true}, {"targetIndexes", Json::array({0, 1})},
         {"jsonFile", "directory.json"}}})}};
    auto directory = Json{{"paths", paths}, {"backtraceGraph", trace}, {"installers", Json::array()}};
    TargetSelection selection;
    std::map<std::string, Json> targets;
    for (const auto name : {std::string("A"), std::string("B")}) {
        const auto i = configuration["targets"].size();
        const auto entry = Json{{"id", name}, {"name", name}, {"directoryIndex", 0}, {"jsonFile", name + ".json"}};
        configuration["targets"].push_back(entry);
        selection.entries.emplace(name, entry);
        targets[name] = Json{{"id", name}, {"name", name}, {"type", "STATIC_LIBRARY"}, {"paths", paths},
            {"backtraceGraph", trace}, {"compileGroups", Json::array({{{"language", "C"}}})},
            {"sources", Json::array({{{"path", name + ".c"}, {"compileGroupIndex", 0}}, {{"path", name + ".h"}}})},
            {"artifacts", Json::array({{{"path", "lib" + name + ".a"}}})},
            {"install", {{"prefix", {{"path", "/usr/local"}}},
                         {"destinations", Json::array({{{"path", "/usr/local/lib"}}})}}}};
        directory["installers"].push_back({{"type", "target"}, {"targetId", name}, {"targetIndex", i},
            {"backtrace", 0}, {"destination", "/usr/local/lib"}, {"paths", Json::array({"lib" + name + ".a"})}});
        directory["installers"].push_back({{"type", "file"}, {"backtrace", 0}, {"destination", "/usr/local/include"},
            {"paths", Json::array({name + ".h"})}});
    }
    const auto math = Json::array({{{"fragment", "m"}, {"backtrace", 1}}});
    const auto link = Json::array({{{"id", "A"}, {"backtrace", 1}}});
    for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"}) {
        targets["A"][key] = math;
        targets["B"][key] = link;
    }
    for (const auto *key : {"dependencies", "compileDependencies", "interfaceCompileDependencies"}) targets["B"][key] = link;
    const auto write = [&](const fs::path &path, const Json &value) {
        fs::remove(path); create_file(path, value.dump());
    };
    const auto plan = [&](const std::set<std::string> &roots) {
        for (const auto &[name, target] : targets) write(reply / (name + ".json"), target);
        write(reply / "directory.json", directory);
        return infer_installed_header_graph(configuration, selection, roots, reply, root);
    };
    const auto both = plan({"B"});
    check(both && both->size() == 2 && both->at("A").at("A.h") == root / "A.h" &&
          both->at("B").at("B.h") == root / "B.h", "Installed public graph ownership not recovered");
    const auto base_only = plan({"A"});
    check(base_only && base_only->size() == 1 && base_only->count("A"), "Unselected installed product leaked");
    targets["B"].erase("interfaceCompileDependencies");
    check(!plan({"B"}), "Private/unproven public link accepted");
    targets["B"]["interfaceCompileDependencies"] = link;
    targets["B"]["sources"].push_back({{"path", "A.h"}});
    check(!plan({"B"}), "Multiply owned installed header accepted");
    targets["B"]["sources"].erase(2);
    directory["installers"][3]["paths"].push_back("A.h");
    check(!plan({"B"}), "Ambiguous multiple installed header groups accepted");
    directory["installers"][3]["paths"].erase(1);
    directory["installers"][2]["targetIndex"] = 0;
    check(!plan({"B"}), "Unrelated installed archive owner accepted");
}
void installed_directory_layout_proof() {
    TempDirectory tmp;
    const auto base = fs::canonical(tmp.path), root = base / "source", build = base / "build";
    fs::create_directories(root / "src/api");
    create_file(root / "CMakeLists.txt", R"(cmake_minimum_required(VERSION 3.20)
project(DirectoryInstall C)
configure_file(config.h.in "${CMAKE_CURRENT_BINARY_DIR}/api/config.h" COPYONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/api/config.h" DESTINATION include/api)
add_subdirectory(src)
)");
    create_file(root / "config.h.in", "#define VALUE 42\n");
    create_file(root / "src/export.h.in", "#define EXPORT\n");
    create_file(root / "src/api/inner.h", "#define INNER 1\n");
    create_file(root / "src/api/ignored.txt", "not a header\n");
    create_file(root / "src/api.h", "#include <api/inner.h>\n");
    create_file(root / "src/api.c", "#include \"api.h\"\nint value(void) { return INNER; }\n");
    const std::string cmake = R"(add_library(Api STATIC api.c)
target_include_directories(Api PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>" "$<BUILD_INTERFACE:${PROJECT_BINARY_DIR}>")
configure_file(export.h.in "${CMAKE_CURRENT_BINARY_DIR}/api/export.h" COPYONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/api/export.h" DESTINATION include/api)
install(TARGETS Api ARCHIVE DESTINATION lib)
install(FILES api.h DESTINATION include)
)";
    const auto configure_fixture = [&](const std::string &filter) {
        fs::remove_all(build);
        fs::remove(root / "src/CMakeLists.txt");
        create_file(root / "src/CMakeLists.txt", cmake + "install(DIRECTORY api DESTINATION include FILES_MATCHING " + filter + ")\n");
        configure(root, build, {}, true);
    };
    const auto plan = [&] {
        const auto reply = build / ".cmake/api/v1/reply";
        const auto configuration = read_configuration(reply, "");
        for (const auto &entry : configuration.at("targets")) {
            if (entry.at("name") != "Api") continue;
            const auto target = read_reply(reply_file(reply, entry));
            return infer_installed_source_headers(configuration, entry, target, reply, root, root, build);
        }
        return std::optional<InstalledHeaderPlan>{};
    };
    configure_fixture("PATTERN \"*.h\"");
    const auto result = plan();
    check(result && result->generated == Strings{"api/config.h", "src/api/export.h"} &&
          result->exported == Strings{"api/config.h=api/config.h", "src/api.h=api.h",
                                      "src/api/export.h=api/export.h", "src/api/inner.h=api/inner.h"},
          "Simple directory install plus two configured public include roots not inferred");
    create_file(build / "unlisted.h", "unproven\n");
    check(!plan(), "Unlisted build root header accepted");
    fs::remove(build / "unlisted.h");
    fs::create_symlink(root / "src/api/inner.h", root / "src/api/alias.h");
    check(!plan(), "Symlink inside installed directory accepted");
    fs::remove(root / "src/api/alias.h");
    create_file(root / "src/api/export.h", "source shadow\n");
    check(!plan(), "Generated install source shadow accepted");
    fs::remove(root / "src/api/export.h");
    configure_fixture("PATTERN \"*.h\" PATTERN \"inner.h\" EXCLUDE");
    check(!plan(), "Additional install filter accepted without proof");
}
void traced_root_installed_header_proof() {
    TempDirectory tmp;
    const auto base = fs::canonical(tmp.path), root = base / "source", build = base / "build";
    fs::create_directories(root / "doc");
    create_file(root / "public.h.in", "#define PUBLIC_VALUE 42\n");
    create_file(root / "private.h.in", "#define PRIVATE_VALUE 1\n");
    create_file(root / "api.h", "#include \"public.h\"\nint value(void);\n");
    create_file(root / "api.c", "#include \"api.h\"\n#include \"private.h\"\nint value(void) { return PUBLIC_VALUE + PRIVATE_VALUE; }\n");
    const std::string cmake = R"(cmake_minimum_required(VERSION 3.20)
project(TraceRoot C)
configure_file(public.h.in "${CMAKE_CURRENT_BINARY_DIR}/public.h")
configure_file(private.h.in "${CMAKE_CURRENT_BINARY_DIR}/private.h")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/check.sym" "TEST { global: *; };")
add_subdirectory(doc)
add_library(Api STATIC api.c api.h "${CMAKE_CURRENT_BINARY_DIR}/public.h")
target_include_directories(Api PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
 "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>")
install(TARGETS Api ARCHIVE DESTINATION lib)
install(FILES api.h "${CMAKE_CURRENT_BINARY_DIR}/public.h" DESTINATION include)
)";
    const auto configure_fixture = [&](const std::string &root_extra, const std::string &child_extra) {
        fs::remove_all(build);
        fs::remove(root / "CMakeLists.txt");
        fs::remove(root / "doc/CMakeLists.txt");
        create_file(root / "CMakeLists.txt", cmake + root_extra);
        create_file(root / "doc/CMakeLists.txt", "message(STATUS \"documentation disabled\")\n" + child_extra);
        configure(root, build, {}, true, build / "cmake2spm-configure-trace.jsonl", root / "CMakeLists.txt");
    };
    const auto plan = [&] {
        const auto reply = build / ".cmake/api/v1/reply";
        const auto configuration = read_configuration(reply, "");
        for (const auto &entry : configuration.at("targets")) {
            if (entry.at("name") != "Api") continue;
            const auto target = read_reply(reply_file(reply, entry));
            return infer_installed_source_headers(configuration, entry, target, reply, root, root, build);
        }
        return std::optional<InstalledHeaderPlan>{};
    };
    configure_fixture("", "");
    const auto result = plan();
    check(result && result->generated == Strings{"private.h", "public.h"} &&
          result->exported == Strings{"api.h", "public.h"},
          "Traced private root header and exact installed public headers not inferred");
    create_file(build / "unlisted.h", "/* unknown */\n");
    check(!plan(), "Untraced root header accepted");
    fs::remove(build / "unlisted.h");
    configure_fixture("file(APPEND \"${CMAKE_CURRENT_BINARY_DIR}/private.h\" \"/* modified */\")\n", "");
    check(!plan(), "Configure-time private header mutation accepted");
    configure_fixture("", "file(WRITE \"${PROJECT_BINARY_DIR}/private.h\" \"/* child mutation */\")\n");
    check(!plan(), "Unproven child header write accepted");
    configure_fixture("execute_process(COMMAND \"${CMAKE_COMMAND}\" -E echo invalid)\n", "");
    check(!plan(), "Unproven configure-time subprocess accepted");
}
void configured_c_source_layout_proof() {
    Fixture f;
    const auto dir = f.build / "amalgamation";
    fs::create_directories(dir);
    const auto first = dir / "one.c", second = dir / "two.c", header = dir / "public.h";
    create_file(first, "int one(void) { return 1; }\n");
    create_file(second, "int two(void) { return 2; }\n");
    create_file(header, "int one(void); int two(void);\n");
    Json target = {
        {"type", "STATIC_LIBRARY"}, {"paths", {{"source", "."}, {"build", "."}}},
        {"backtraceGraph", {{"commands", Json::array({"target_include_directories"})},
                             {"nodes", Json::array({{{"command", 0}}})}}},
        {"sources", Json::array({{{"path", first.string()}, {"compileGroupIndex", 0}},
                                 {{"path", header.string()}},
                                 {{"path", second.string()}, {"compileGroupIndex", 0}}})},
        {"compileGroups", Json::array({{{"language", "C"}, {"sourceIndexes", Json::array({0, 2})},
            {"includes", Json::array({{{"path", dir.string()}, {"backtrace", 0}}})}}})},
        {"interfaceIncludes", Json::array({{{"path", dir.string()}}})}
    };
    const auto plan = [&] { return infer_configured_source_layout(target, f.source, f.build); };
    const auto inferred = plan();
    check(inferred && inferred->headers == Strings{"amalgamation/public.h"} &&
          inferred->sources == Strings{"amalgamation/one.c", "amalgamation/two.c"},
          "Configured C source layout lost actual input list");
    check(!exists_any(f.source / "amalgamation"), "Read-only inference wrote output");
    create_file(dir / "extra.h", "/* unrelated */\n");
    check(!plan(), "Unlisted generated input accepted");
    fs::remove(dir / "extra.h");
    target["sources"][0]["isGenerated"] = true;
    check(!plan(), "Build-rule source accepted");
    target["sources"][0].erase("isGenerated");
    target["compileGroups"][0]["sourceIndexes"] = Json::array({0});
    check(!plan(), "Missing C compile-source index accepted");
    target["compileGroups"][0]["sourceIndexes"] = Json::array({0, 2});
    target["orderDependencies"] = Json::array({{{"id", "utility"}}});
    check(!plan(), "Build utility edge accepted");
    target.erase("orderDependencies");
    fs::create_directories(f.source / "amalgamation");
    check(!plan(), "Shadowing a source directory accepted");
    fs::remove(f.source / "amalgamation");
    fs::remove(header);
    fs::create_symlink(first, header);
    check(!plan(), "Symlinked header accepted");
}

void configured_cpp_source_layout_proof() {
    Fixture f;
    const auto dir = f.build / "amalgamation";
    fs::create_directories(dir);
    const auto first = dir / "one.cpp", second = dir / "two.cxx", third = dir / "three.cc", header = dir / "public.hpp";
    create_file(first, "int one() { return 1; }\n");
    create_file(second, "int two() { return 2; }\n");
    create_file(third, "int three() { return 3; }\n");
    create_file(header, "int one(); int two(); int three();\n");
    Json target = {
        {"type", "STATIC_LIBRARY"}, {"paths", {{"source", "."}, {"build", "."}}},
        {"backtraceGraph", {{"commands", Json::array({"target_include_directories"})},
                             {"nodes", Json::array({{{"command", 0}}})}}},
        {"sources", Json::array({{{"path", first.string()}, {"compileGroupIndex", 0}},
                                 {{"path", header.string()}},
                                 {{"path", second.string()}, {"compileGroupIndex", 0}},
                                 {{"path", third.string()}, {"compileGroupIndex", 0}}})},
        {"compileGroups", Json::array({{{"language", "CXX"}, {"sourceIndexes", Json::array({0, 2, 3})},
            {"includes", Json::array({{{"path", dir.string()}, {"backtrace", 0}}})}}})},
        {"interfaceIncludes", Json::array({{{"path", dir.string()}}})}
    };
    const auto plan = [&] { return infer_configured_source_layout(target, f.source, f.build); };
    const auto inferred = plan();
    check(inferred && inferred->headers == Strings{"amalgamation/public.hpp"} &&
          inferred->sources == Strings{"amalgamation/one.cpp", "amalgamation/three.cc", "amalgamation/two.cxx"},
          "Configured C++ source layout lost actual input list");
    check(!exists_any(f.source / "amalgamation"), "Read-only inference wrote output");
    target["compileGroups"][0]["language"] = "C";
    check(!plan(), "C++ sources accepted in C compile group");
    target["compileGroups"][0]["language"] = "CXX";
    create_file(dir / "extra.hpp", "/* unrelated */\n");
    check(!plan(), "Unlisted generated C++ header accepted");
    fs::remove(dir / "extra.hpp");
    target["sources"][0]["isGenerated"] = true;
    check(!plan(), "Build-rule C++ source accepted");
    target["sources"][0].erase("isGenerated");
    const auto staged = stage_generated_sources(f.source, f.build, inferred->sources);
    check(staged.size() == 3 && fs::is_regular_file(f.source / "amalgamation/one.cpp") &&
          fs::is_regular_file(f.source / "amalgamation/three.cc") &&
          fs::is_regular_file(f.source / "amalgamation/two.cxx"), "C++ sources not staged");
    rejects([&] { stage_generated_sources(f.source, f.build, {"amalgamation/one.cpp"}); },
            "would overwrite");
    rejects([&] { stage_generated_sources(f.source, f.build, {"amalgamation/public.hpp"}); },
            "Expected a relative configure-generated C or C++ source");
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
    const auto apple_plan = [&] {
        f.plan(); // refresh the fixture File API replies
        return infer_apple_graph_configured_headers(f.options, f.configuration, f.reply, f.source, f.source, f.build);
    };
    const auto apple = apple_plan();
    check(apple && apple->generated == Strings{"left/private/configured.h"} &&
          apple->by_target.size() == 1 && apple->by_target.at("Left-id") == std::set<fs::path>{file},
          "Automatic Apple graph must infer only its unique reachable private header");
    check(!exists_any(f.source / "left/private/configured.h"), "Apple graph preflight wrote headers");
    f.targets.at("Right")["sources"].push_back({{"path", file.string()}});
    check(!apple_plan(), "Apple graph inferred a header listed by a second target");
    f.targets.at("Right")["sources"].erase(2);
    leaf["orderDependencies"] = Json::array({{{"id", "Utility-id"}}});
    check(!apple_plan(), "Apple graph inferred a utility-associated header");
    leaf.erase("orderDependencies");
    leaf["interfaceIncludes"].push_back({{"path", file.parent_path().string()}});
    check(!f.plan(), "Public build include must not be inferred as private");
    check(!apple_plan(), "Apple graph inferred a public build include");
    leaf["interfaceIncludes"].erase(1);
    root["compileGroups"][0]["includes"].push_back({{"path", file.parent_path().string()}});
    check(!f.plan(), "Another target's build include must not be inferred");
    check(!apple_plan(), "Apple graph inferred another target's build include");
    root["compileGroups"][0]["includes"].erase(1);
    root["interfaceCompileDependencies"][0]["backtrace"] = 3;
    check(!f.plan(), "Unproven PUBLIC edge must not infer headers");
    check(!apple_plan(), "Apple graph should not infer through an unproven PUBLIC edge");
    root.erase("interfaceCompileDependencies");
    auto private_plan = apple_plan();
    check(private_plan && private_plan->by_target.at("Left-id") == std::set<fs::path>{file},
          "Automatic Apple graph lost the direct PRIVATE source owner's header");
    // The full configure trace can prove unlisted root configure_file output
    // only when there is exactly one private include owner in the whole model.
    const auto saved_leaf = leaf;
    leaf["paths"] = {{"source", "."}, {"build", "."}};
    leaf["sources"].erase(1);
    create_file(f.source / "CMakeLists.txt", "# fixture\n");
    create_file(f.source / "left/configured.h.in", "#define VALUE @VALUE@\n");
    const auto trace_path = f.build / "cmake2spm-unknown-archives.jsonl";
    const Json trace_record = {{"file", (f.source / "CMakeLists.txt").string()}, {"cmd", "configure_file"},
                               {"frame", 1}, {"global_frame", 1},
                               {"args", Json::array({"left/configured.h.in", file.string(), "@ONLY"})}};
    const auto write_trace = [&](const std::vector<Json> &records) {
        fs::remove(trace_path);
        std::string data = "{\"version\":{\"major\":1}}\n";
        for (const auto &record : records) data += record.dump() + "\n";
        create_file(trace_path, data);
    };
    write_trace({trace_record});
    auto trace_plan = apple_plan();
    check(trace_plan && trace_plan->generated == Strings{"left/private/configured.h"} &&
          trace_plan->by_target.at("Left-id") == std::set<fs::path>{file},
          "Exactly traced root configure_file output was not inferred for a unique PRIVATE owner");
    write_trace({trace_record, trace_record});
    check(!apple_plan(), "Duplicate configure producers were inferred");
    auto foreign = trace_record;
    foreign["file"] = (f.build / "external-helper.cmake").string();
    write_trace({trace_record, foreign});
    check(!apple_plan(), "External configure producer of the same output was ignored");
    auto custom = trace_record; custom["cmd"] = "add_custom_command";
    custom["file"] = (f.build / "external-helper.cmake").string();
    write_trace({trace_record, custom});
    check(!apple_plan(), "Build-rule producer in full configure trace was ignored");
    write_trace({trace_record});
    auto &unselected = f.targets.at("Right");
    unselected["compileGroups"][0]["includes"].push_back({{"path", file.parent_path().string()}});
    check(!apple_plan(), "Unlisted output claimed by an unselected target was inferred");
    unselected["compileGroups"][0]["includes"].erase(2);
    fs::remove(trace_path);
    check(!apple_plan(), "Unlisted header inferred without configure evidence");
    // An explicit utility mapping is different from automatically inferring
    // an ignored order dependency: only the declared root utility may coexist
    // with a separately proven configure_file output.
    leaf["backtraceGraph"] = {{"commands", Json::array({"add_dependencies"})},
                               {"nodes", Json::array({{{"command", 0}}})}};
    leaf["orderDependencies"] = Json::array({{{"id", "Utility-id"}, {"backtrace", 0}}});
    f.targets["Utility"] = {{"name", "Utility"}, {"id", "Utility-id"}, {"type", "UTILITY"},
                             {"paths", {{"source", "."}, {"build", "."}}}};
    f.configuration["targets"].push_back({{"name", "Utility"}, {"id", "Utility-id"}, {"jsonFile", "Utility.json"}});
    auto utility_trace = trace_record;
    utility_trace["cmd"] = "add_custom_target";
    utility_trace["args"] = Json::array({"Utility", "COMMAND", "false"});
    write_trace({utility_trace, trace_record});
    const auto prebuilt = plan_prebuilt_headers(f.source, {"Utility=left/private/configured.h"}, {}, true);
    const auto infer_utility = [&] {
        f.plan();
        return infer_declared_configured_utility_headers(f.options, f.configuration, f.reply,
            f.source, f.source, f.build, prebuilt);
    };
    const auto utility_plan = infer_utility();
    check(utility_plan.generated == Strings{"left/private/configured.h"} &&
          utility_plan.by_target.at("Left-id") == std::set<fs::path>{file},
          "Explicit utility mapping did not infer its separately traced configure header");
    utility_trace["args"].push_back("BYPRODUCTS");
    utility_trace["args"].push_back(file.string());
    write_trace({utility_trace, trace_record});
    rejects(infer_utility, "proven private configure_file");
    utility_trace["args"] = Json::array({"Other", "COMMAND", "false"});
    write_trace({utility_trace, trace_record});
    rejects(infer_utility, "proven private configure_file");
    fs::remove(trace_path);
    f.targets.erase("Utility");
    f.configuration["targets"].erase(f.configuration["targets"].size() - 1);
    leaf = saved_leaf;
    const Json wrapper_edge = {{"id", "Wrapper-id"}, {"backtrace", 0}};
    for (const auto *key : {"linkLibraries", "compileDependencies", "interfaceLinkLibraries", "dependencies"})
        root[key] = Json::array({wrapper_edge});
    const Json wrapper = {{"id", "Wrapper-id"}, {"name", "Wrapper"}, {"type", "INTERFACE_LIBRARY"},
                          {"backtraceGraph", root.at("backtraceGraph")},
                          {"interfaceLinkLibraries", Json::array({edge})},
                          {"interfaceCompileDependencies", Json::array({edge})}};
    create_file(f.reply / "Wrapper.json", wrapper.dump());
    f.configuration["abstractTargets"] = Json::array({{{"id", "Wrapper-id"}, {"name", "Wrapper"},
                                                       {"jsonFile", "Wrapper.json"}}});
    check(!apple_plan(), "Forwarded header inferred without opt-in");
    f.options.forward_private_interfaces = true;
    private_plan = apple_plan();
    check(private_plan && private_plan->generated == Strings{"left/private/configured.h"} &&
          private_plan->by_target.at("Left-id") == std::set<fs::path>{file},
          "Proven PRIVATE wrapper lost the distinct source owner's configured header");
    auto invalid_wrapper = wrapper;
    invalid_wrapper["interfaceCompileDependencies"] = Json::array();
    fs::remove(f.reply / "Wrapper.json");
    create_file(f.reply / "Wrapper.json", invalid_wrapper.dump());
    check(!apple_plan(), "Unproven wrapper accepted by configured header inference");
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
        else if (name == "bounded_configure_script_discovery") bounded_configure_script_discovery();
        else if (name == "default_root_trace_requires_single_owner") default_root_trace_requires_single_owner();
        else if (name == "default_independent_products") default_independent_products();
        else if (name == "configured_input_planning") configured_input_planning();
        else if (name == "rejects_cross_product_configured_headers") rejects_cross_product_configured_headers();
        else if (name == "namespaced_install_headers_proof") namespaced_install_headers_proof();
        else if (name == "local_configure_module_proof") local_configure_module_proof();
        else if (name == "unused_threads_probe_proof") unused_threads_probe_proof();
        else if (name == "generated_source_list_proof") generated_source_list_proof();
        else if (name == "split_install_metadata_proof") split_install_metadata_proof();
        else if (name == "installed_header_layout_proof") installed_header_layout_proof();
        else if (name == "subdirectory_configured_install_proof") subdirectory_configured_install_proof();
        else if (name == "auxiliary_install_trace_proof") auxiliary_install_trace_proof();
        else if (name == "private_root_install_trace_proof") private_root_install_trace_proof();
        else if (name == "installed_header_graph_proof") installed_header_graph_proof();
        else if (name == "installed_directory_layout_proof") installed_directory_layout_proof();
        else if (name == "traced_root_installed_header_proof") traced_root_installed_header_proof();
        else if (name == "configured_c_source_layout_proof") configured_c_source_layout_proof();
        else if (name == "configured_cpp_source_layout_proof") configured_cpp_source_layout_proof();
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
