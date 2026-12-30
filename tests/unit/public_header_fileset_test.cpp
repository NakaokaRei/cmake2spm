#include "public_header_fileset.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    TempDirectory scratch;
    fs::path root = fs::canonical(scratch.path) / "source", build = fs::canonical(scratch.path) / "build";
    fs::path source_dir = root / "src/SDK", build_dir = build / "src/SDK";
    Json target;
    Fixture() {
        fs::create_directories(source_dir);
        fs::create_directories(build_dir);
        create_file(source_dir / "value.cpp", "int answer(){return 42;}\n");
        create_file(source_dir / "api.hpp", "int answer();\n");
        create_file(source_dir / "private.h", "/* not a public header */\n");
        create_file(build_dir / "config.h", "#define VALUE 42\n");
        const auto include = Json::array({{{"path", (source_dir / "..").string()}},
                                           {{"path", (build_dir / "..").string()}}});
        const Json source_header{{"path", "src/SDK/api.hpp"}, {"fileSetIndex", 0}, {"fileSetIndexes", Json::array({0})}};
        const Json build_header{{"path", (build_dir / "config.h").string()}, {"fileSetIndex", 0}, {"fileSetIndexes", Json::array({0})}};
        target = {{"type", "STATIC_LIBRARY"}, {"paths", {{"source", "src/SDK"}, {"build", "src/SDK"}}},
                  {"compileGroups", Json::array({{{"language", "CXX"}, {"includes", include}}})},
                  {"interfaceIncludes", include}, {"fileSets", Json::array({{{"name", "api"}, {"type", "HEADERS"},
                      {"visibility", "PUBLIC"}, {"baseDirectories", Json::array({"src/SDK/..", (build_dir / "..").string()})}}})},
                  {"backtraceGraph", {{"commands", Json::array({"target_sources"})}, {"nodes", Json::array({{{"command", 0}}})}}},
                  {"interfaceSources", Json::array({source_header, build_header})},
                  {"sources", Json::array({{{"path", "src/SDK/value.cpp"}, {"compileGroupIndex", 0}}, source_header, build_header})}};
        target["sources"][1]["backtrace"] = 0;
        target["sources"][2]["backtrace"] = 0;
    }
    std::optional<InstalledHeaderPlan> plan() const { return infer_public_header_fileset(target, root, build); }
};

void proven_members() {
    Fixture f;
    auto plan = f.plan();
    check(plan && plan->generated == Strings{"src/SDK/config.h"} &&
          plan->exported == Strings{"src/SDK/api.hpp=SDK/api.hpp", "src/SDK/config.h=SDK/config.h"},
          "Source/build file-set declaration was not preserved");
    check(!exists_any(f.source_dir / "config.h"), "Inference mutated source");
    f.target["linkLibraries"] = Json::array({{{"fragment", "dl"}, {"backtrace", 0}}});
    check(f.plan().has_value(), "Literal native link should remain for normal validation");
    f.target["linkLibraries"][0]["fragment"] = "unknown";
    check(!f.plan(), "Unknown link accepted");
    f.target.erase("linkLibraries");
    f.target["fileSets"][0]["baseDirectories"].erase(1);
    f.target["compileGroups"][0]["includes"].erase(1);
    f.target["interfaceIncludes"].erase(1);
    f.target["interfaceSources"].erase(1);
    f.target["sources"].erase(2);
    plan = f.plan();
    check(plan && plan->generated.empty() && plan->exported == Strings{"src/SDK/api.hpp=SDK/api.hpp"},
          "Source-only PUBLIC file set failed");
}
struct MultipleFixture {
    Fixture f;
    fs::path api = f.source_dir / "include/SDK/API.hpp";
    fs::path compat = f.source_dir / "compatibility/SDK/Compat.hpp";
    fs::path config = f.build_dir / "generated/SDK/Config.h";
    fs::path hidden = f.source_dir / "private/Detail.hpp";
    MultipleFixture() {
        for (const auto &file : {api, compat, config, hidden}) {
            fs::create_directories(file.parent_path());
            create_file(file, "/* fixture header */\n");
        }
        fs::remove(f.build_dir / "config.h");
        auto &target = f.target;
        target["fileSets"] = Json::array();
        target["interfaceSources"] = Json::array();
        target["interfaceIncludes"] = Json::array();
        target["compileGroups"][0]["includes"] = Json::array();
        target["sources"].erase(2);
        target["sources"].erase(1);
        const auto add = [&](std::string name, const fs::path &base, const fs::path &file, bool is_public) {
            const auto index = target["fileSets"].size();
            target["fileSets"].push_back({{"name", name}, {"type", "HEADERS"},
                {"visibility", is_public ? "PUBLIC" : "PRIVATE"}, {"baseDirectories", Json::array({base.string()})}});
            const Json include{{"path", base.string()}};
            const Json member{{"path", file.string()}, {"fileSetIndex", index}, {"fileSetIndexes", Json::array({index})}};
            target["compileGroups"][0]["includes"].push_back(include);
            if (is_public) {
                target["interfaceIncludes"].push_back(include);
                target["interfaceSources"].push_back(member);
            }
            auto listed = member;
            listed["backtrace"] = 0;
            target["sources"].push_back(listed);
        };
        add("api", api.parent_path().parent_path(), api, true);
        add("compat", compat.parent_path().parent_path(), compat, true);
        add("generated", config.parent_path().parent_path(), config, true);
        add("implementation", hidden.parent_path(), hidden, false);
    }
};

void multiple_sets() {
    MultipleFixture m;
    const auto plan = m.f.plan();
    check(plan && plan->generated == Strings{"src/SDK/generated/SDK/Config.h"} &&
          plan->exported == Strings{"src/SDK/compatibility/SDK/Compat.hpp=SDK/Compat.hpp",
                                   "src/SDK/generated/SDK/Config.h=SDK/Config.h",
                                   "src/SDK/include/SDK/API.hpp=SDK/API.hpp"},
          "Independent public sets lost namespace or leaked private header");
    auto &target = m.f.target;
    const auto original = target;
    target["fileSets"][0]["baseDirectories"].push_back(m.api.parent_path().string());
    check(!m.f.plan(), "Nested base directories in a single set accepted"); target = original;
    target["interfaceSources"].push_back(target["sources"][4]);
    check(!m.f.plan(), "Private member exported through interface metadata"); target = original;
    target["sources"][4]["fileSetIndexes"] = Json::array({3, 0});
    check(!m.f.plan(), "Ambiguous membership accepted"); target = original;
    target["interfaceIncludes"].push_back({{"path", m.hidden.parent_path().string()}});
    check(!m.f.plan(), "Private base was exposed publicly"); target = original;
    target["fileSets"][3]["baseDirectories"] = Json::array({m.config.parent_path().string()});
    check(!m.f.plan(), "Private build set accepted"); target = original;
    const auto duplicate = m.compat.parent_path() / "API.hpp";
    create_file(duplicate, "/* conflicting export */\n");
    target["interfaceSources"][1]["path"] = duplicate.string();
    target["sources"][2]["path"] = duplicate.string();
    check(!m.f.plan(), "Conflicting public names accepted across sets");
}
void overlapping_memberships() {
    Fixture f;
    auto &t = f.target;
    t["fileSets"][0]["baseDirectories"] = Json::array({"src/SDK"});
    t["fileSets"].push_back({{"name", "implementation"}, {"type", "HEADERS"},
                            {"visibility", "PRIVATE"}, {"baseDirectories", Json::array({"src/SDK"})}});
    const auto includes = Json::array({{{"path", f.source_dir.string()}}});
    t["compileGroups"][0]["includes"] = includes;
    t["interfaceIncludes"] = includes;
    t["sources"].erase(2);
    t["backtraceGraph"]["nodes"].push_back({{"command", 0}});
    t["sources"][1]["fileSetIndex"] = 1;
    t["sources"][1]["fileSetIndexes"] = Json::array({0, 1});
    t["sources"][1]["backtraces"] = Json::array({0, 1});
    t["sources"].push_back({{"path", "src/SDK/private.h"}, {"fileSetIndex", 1},
                              {"fileSetIndexes", Json::array({1})}, {"backtrace", 1}});
    t.erase("interfaceSources"); // CMake's latest PRIVATE membership omits it.
    auto p = f.plan();
    check(p && p->generated.empty() && p->exported == Strings{"src/SDK/api.hpp=api.hpp"},
          "PUBLIC then PRIVATE overlap did not preserve exact exported header");

    const auto original = t;
    check(private_fileset_overlaps_public_root(t, f.root, f.source_dir),
          "Overlapping PRIVATE root should reject a broad automatic fallback");
    check(!private_fileset_overlaps_public_root(t, f.root, f.root / "separate"),
          "Unrelated include directory rejected");
    t["sources"][1]["backtraces"] = Json::array({0, 0});
    check(!f.plan(), "Unproven overlap accepted"); t = original;
    t["sources"][1]["fileSetIndexes"] = Json::array({0, 1, 1});
    check(!f.plan(), "Duplicate membership accepted"); t = original;
    t["fileSets"][1]["baseDirectories"] = Json::array({"src"});
    check(!f.plan(), "Different public and private base accepted"); t = original;

    // Reverse the sets and retain the interface entry, as CMake does when
    // the latest membership is PUBLIC.
    std::swap(t["fileSets"][0], t["fileSets"][1]);
    t["sources"][2]["fileSetIndex"] = 0;
    t["sources"][2]["fileSetIndexes"] = Json::array({0});
    t["interfaceSources"] = Json::array({t["sources"][1]});
    t["interfaceSources"][0].erase("backtrace");
    t["interfaceSources"][0].erase("backtraces");
    p = f.plan();
    check(p && p->exported == Strings{"src/SDK/api.hpp=api.hpp"},
          "PRIVATE then PUBLIC overlap did not preserve exact exported header");
    const auto reversed = t;
    t.erase("interfaceSources");
    check(!f.plan(), "Missing interface evidence despite PUBLIC latest accepted"); t = reversed;
    t["interfaceSources"][0]["fileSetIndexes"] = Json::array({1});
    check(!f.plan(), "Inconsistent interface membership accepted");
}
void rejects_unproven() {
    Fixture f;
    const auto saved = f.target;
    auto reset = [&] { f.target = saved; };
    f.target["fileSets"][0]["visibility"] = "PRIVATE";
    check(!f.plan(), "PRIVATE file set accepted"); reset();
    f.target["fileSets"][0]["type"] = "CXX_MODULES";
    check(!f.plan(), "C++ module set accepted"); reset();
    f.target["interfaceSources"][1]["fileSetIndexes"] = Json::array({0, 1});
    check(!f.plan(), "Ambiguous member accepted"); reset();
    f.target["sources"][1]["backtrace"] = 99;
    check(!f.plan(), "Unproven source membership accepted"); reset();
    f.target["interfaceSources"].erase(1);
    check(!f.plan(), "Missing public member accepted"); reset();
    f.target["sources"][1]["compileGroupIndex"] = 0;
    check(!f.plan(), "Compiled public header accepted"); reset();
    f.target["interfaceIncludes"][0]["isSystem"] = true;
    check(!f.plan(), "System include accepted"); reset();
    f.target["orderDependencies"] = Json::array({{{"id", "utility"}}});
    check(!f.plan(), "Order-only dependency accepted"); reset();
    create_file(f.source_dir / "config.h", "/* shadow */\n");
    check(!f.plan(), "Generated mirror overwrote source header");
    fs::remove(f.source_dir / "config.h");
    create_file(f.build_dir / "unknown.h", "/* unlisted */\n");
    check(!f.plan(), "Undeclared header in build include root accepted");
    fs::remove(f.build_dir / "unknown.h");
    fs::remove(f.source_dir / "api.hpp");
    fs::create_symlink(f.source_dir / "private.h", f.source_dir / "api.hpp");
    check(!f.plan(), "Symlinked public header accepted");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "proven_members") proven_members();
        else if (name == "rejects_unproven") rejects_unproven();
        else if (name == "multiple_sets") multiple_sets();
        else if (name == "overlapping_memberships") overlapping_memberships();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
