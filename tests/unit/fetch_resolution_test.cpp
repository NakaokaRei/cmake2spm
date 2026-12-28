#include "fetch_resolution.hpp"
#include "files.hpp"

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <spawn.h>
#include <sys/wait.h>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string_view>

extern char **environ;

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
    fs::path root = fs::canonical(temporary.path);
    FetchResolution normal, replay;

    Fixture() {
        initialize(normal, "normal", false);
        initialize(replay, "replay", true);
    }

    void initialize(FetchResolution &value, const char *name, bool staged) {
        auto base = root / name;
        value.source = base / "source";
        value.build = base / "build";
        value.reply = value.build / "reply";
        value.products = {"Root"};
        const auto vendor = staged ? value.source / "SwiftPMFetchContent/vendor" : value.build / "_deps/vendor-src";
        const auto vendor_build = value.build / "_deps/vendor-build";
        value.fetched = {{"vendor", vendor}};
        fs::create_directories(value.source / "src");
        fs::create_directories(value.source / "include");
        fs::create_directories(value.reply);
        fs::create_directories(vendor);
        fs::create_directories(vendor_build);
        create_file(value.source / "CMakeLists.txt", "# parent");
        create_file(value.source / "src/Root.c", "int root(void) { return 42; }");
        create_file(value.source / "include/Root.h", "int root(void);");
        create_file(vendor / "CMakeLists.txt", "# fetched");
        create_file(vendor / "Vendor.c", "int vendor(void) { return 42; }");
        create_file(vendor / "Vendor.h", "int vendor(void);");
        const auto root_id = std::string("Root-") + name, vendor_id = std::string("Vendor-") + name;
        const auto trace = [](const std::string &file) {
            return Json{{"files", Json::array({file})}, {"commands", Json::array({"target_link_libraries"})},
                        {"nodes", Json::array({Json{{"file",0}}, Json{{"file",0},{"command",0},{"line",2},{"parent",0}}})}};
        };
        const auto edge = Json{{"id",vendor_id},{"backtrace",1}};
        const auto root_target = Json{
            {"name","Root"},{"id",root_id},{"type","STATIC_LIBRARY"},
            {"paths",{{"source","."},{"build","."}}},{"backtraceGraph",trace("CMakeLists.txt")},
            {"sources",Json::array({Json{{"path","src/Root.c"},{"compileGroupIndex",0}}})},
            {"compileGroups",Json::array({Json{{"language","C"},{"includes",Json::array({
                Json{{"path",(value.source/"include").string()}},Json{{"path",vendor.string()}}})}}})},
            {"dependencies",Json::array({edge})},{"compileDependencies",Json::array({edge})},
            {"linkLibraries",Json::array({edge})},{"interfaceLinkLibraries",Json::array({edge})}};
        const auto vendor_target = Json{
            {"name","Vendor"},{"id",vendor_id},{"type","STATIC_LIBRARY"},
            {"paths",{{"source",vendor.string()},{"build",vendor_build.string()}}},
            {"backtraceGraph",trace((vendor/"CMakeLists.txt").string())},
            {"sources",Json::array({Json{{"path",(vendor/"Vendor.c").string()},{"compileGroupIndex",0}}})},
            {"compileGroups",Json::array({Json{{"language","C"},{"includes",Json::array({Json{{"path",vendor.string()}}})}}})}};
        value.configuration = {{"targets",Json::array({
            Json{{"name","Root"},{"id",root_id},{"jsonFile","root.json"}},
            Json{{"name","Vendor"},{"id",vendor_id},{"jsonFile","vendor.json"}}})}};
        create_file(value.reply / "root.json",root_target.dump());
        create_file(value.reply / "vendor.json",vendor_target.dump());
    }

    FetchRoots discover() const {
        return discover_resolved_fetch_sources(normal.configuration, normal.reply, normal.source,
                                               normal.build, normal.products);
    }

    void match() const { require_matching_fetch_resolutions(normal,replay); }
    static void mutate(const FetchResolution &value, const std::string &name,
                       const std::function<void(Json &)> &edit) {
        const auto file = value.reply / name;
        auto target = read_reply(file);
        edit(target);
        fs::remove(file);
        create_file(file,target.dump());
    }
};

void matching() {
    Fixture f;
    check(f.discover() == f.normal.fetched,"Wrong fetched source");
    f.match();
}

void build_dependency_order() {
    Fixture f;
    for (auto *resolution : {&f.normal, &f.replay}) {
        auto helper = read_reply(resolution->reply / "root.json");
        const auto helper_id = "Helper-" + helper.at("id").get<std::string>();
        helper["id"] = helper_id;
        helper["name"] = "Helper";
        helper["sources"] = Json::array({Json{{"path", "src/Helper.c"}, {"compileGroupIndex", 0}}});
        helper["compileGroups"] = Json::array({Json{{"language", "C"}}});
        for (const auto *field : {"dependencies", "compileDependencies", "linkLibraries", "interfaceLinkLibraries"})
            helper.erase(field);
        create_file(resolution->source / "src/Helper.c", "int helper(void) { return 0; }");
        create_file(resolution->reply / "helper.json", helper.dump());
        resolution->configuration["targets"].push_back({{"name", "Helper"}, {"id", helper_id},
            {"jsonFile", "helper.json"}});
        Fixture::mutate(*resolution, "root.json", [&](Json &node) {
            const Json edge = {{"id", helper_id}, {"backtrace", 1}};
            node["dependencies"].push_back(edge);
            node["linkLibraries"].push_back(edge);
            node["interfaceLinkLibraries"].push_back(edge);
            node["compileDependencies"].push_back(edge);
            if (resolution == &f.replay) std::reverse(node["dependencies"].begin(), node["dependencies"].end());
        });
    }
    f.match();
    Fixture::mutate(f.replay, "root.json", [](Json &node) {
        std::reverse(node["linkLibraries"].begin(), node["linkLibraries"].end());
    });
    rejects([&] { f.match(); }, "target graph differs");
    Fixture::mutate(f.replay, "root.json", [](Json &node) {
        std::reverse(node["linkLibraries"].begin(), node["linkLibraries"].end());
        node["dependencies"].erase(node["dependencies"].begin());
    });
    rejects([&] { f.match(); }, "target graph differs");
}

void multiple_targets_one_source() {
    Fixture f;
    for (auto *resolution : {&f.normal, &f.replay}) {
        const auto source = resolution->fetched.at("vendor");
        auto second = read_reply(resolution->reply / "vendor.json");
        const auto id = "VendorSecond-" + second.at("id").get<std::string>();
        second["id"] = id;
        second["name"] = "VendorSecond";
        second["sources"][0]["path"] = (source / "VendorSecond.c").generic_string();
        create_file(source / "VendorSecond.c", "int second(void) { return 1; }");
        create_file(resolution->reply / "second.json", second.dump());
        resolution->configuration["targets"].push_back({{"name","VendorSecond"},{"id",id},{"jsonFile","second.json"}});
        Fixture::mutate(*resolution,"root.json",[&](Json &target) {
            const Json edge = {{"id",id},{"backtrace",1}};
            for (const auto *field : {"dependencies","compileDependencies","linkLibraries","interfaceLinkLibraries"})
                target[field].push_back(edge);
        });
    }
    FetchSubdirs subdirs;
    const auto roots = discover_resolved_fetch_sources(f.normal.configuration, f.normal.reply,
        f.normal.source, f.normal.build, f.normal.products, &subdirs);
    check(roots == f.normal.fetched && subdirs == FetchSubdirs{{"vendor",{}}},
          "Two evaluated targets must map to one declared source and entry");
    f.match();
    const auto inconsistent = f.normal.fetched.at("vendor") / "other";
    fs::create_directory(inconsistent);
    create_file(inconsistent / "CMakeLists.txt", "# different entry");
    Fixture::mutate(f.normal,"second.json",[&](Json &target) {
        target["paths"]["source"] = inconsistent.generic_string();
    });
    rejects([&] {
        FetchSubdirs found;
        discover_resolved_fetch_sources(f.normal.configuration,f.normal.reply,
            f.normal.source,f.normal.build,f.normal.products,&found);
    },"disagree on the declared source subdirectory");
}

void fixture_command(Strings command) {
    std::vector<char *> argv;
    for (auto &value : command) argv.push_back(value.data());
    argv.push_back(nullptr);
    pid_t pid;
    check(posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) == 0,
          "Could not start Git fixture command");
    int status;
    while (waitpid(pid, &status, 0) < 0)
        check(errno == EINTR, "Could not wait for Git fixture command");
    check(WIFEXITED(status) && WEXITSTATUS(status) == 0, "Git fixture command failed");
}

void verified_git_source() {
    Fixture f;
    const auto source = f.normal.fetched.at("vendor");
    const std::string url = "https://example.invalid/vendor.git";
    fixture_command({"git", "-C", source.string(), "init", "-q", "-b", "pinned"});
    fixture_command({"git", "-C", source.string(), "add", "."});
    fixture_command({"git", "-C", source.string(), "-c", "user.name=Fixture",
         "-c", "user.email=fixture@example.invalid", "-c", "commit.gpgsign=false", "commit", "-q", "-m", "Fixture"});
    fixture_command({"git", "-C", source.string(), "remote", "add", "origin", url});
    std::ifstream head(source / ".git/refs/heads/pinned");
    std::string commit;
    std::getline(head,commit);
    check(commit.size()==40,"Expected fixture commit ID");
    f.normal.git_pins.emplace("vendor",std::make_pair(commit,url));
    f.replay.git_pins = f.normal.git_pins;
    f.match();
    f.replay.git_pins.at("vendor").first = std::string(40,'0');
    rejects([&] { f.match(); }, "matching products");
    f.replay.git_pins = f.normal.git_pins;
    auto wrong = f.normal.git_pins;
    wrong.at("vendor").first = std::string(40,'0');
    f.normal.git_pins = wrong;
    f.replay.git_pins = wrong;
    rejects([&] { f.match(); }, "cmake failed");
    f.normal.git_pins.at("vendor").first = commit;
    f.replay.git_pins = f.normal.git_pins;
    fixture_command({"git", "-C", source.string(), "remote", "set-url", "origin", "https://example.invalid/other.git"});
    rejects([&] { f.match(); }, "cmake failed");
    fixture_command({"git", "-C", source.string(), "remote", "set-url", "origin", url});
    create_file(source / "untracked.h", "#define UNTRACKED 1");
    rejects([&] { f.match(); }, "cmake failed");
    fs::remove(source / "untracked.h");
    f.match();
    const auto shallow = f.root / "shallow";
    fixture_command({"git", "-c", "protocol.file.allow=always", "clone", "-q", "--depth", "1",
                     "file://" + source.string(), shallow.string()});
    fixture_command({"git", "-C", shallow.string(), "remote", "set-url", "origin", url});
    rejects([&] { verify_git_snapshot(shallow,commit,url); }, "cmake failed");
    fs::create_directory(f.replay.fetched.at("vendor") / ".git");
    rejects([&] { f.match(); }, "must not carry repository metadata");
}

void changed_graph() {
    Fixture f;
    Fixture::mutate(f.replay,"root.json",[](Json &target) {
        target["compileGroups"][0]["defines"] = Json::array({Json{{"define","CHANGED=1"}}});
    });
    rejects([&] { f.match(); },"target graph differs");
}

void changed_link_site() {
    Fixture f;
    Fixture::mutate(f.replay,"root.json",[](Json &target) {
        target["backtraceGraph"]["nodes"][1]["line"] = 42;
    });
    rejects([&] { f.match(); },"target graph differs");
}

void changed_source_tree() {
    Fixture f;
    fs::remove(f.replay.source / "include/Root.h");
    create_file(f.replay.source / "include/Root.h", "int mutated(void);");
    rejects([&] { f.match(); },"Source files differ");
    fs::remove(f.replay.source / "include/Root.h");
    create_file(f.replay.source / "include/Root.h", "int root(void);");
    create_file(f.replay.source / "extensionless", "#define EXTRA 1");
    rejects([&] { f.match(); },"Source files differ");
}

void changed_fetched_tree() {
    Fixture f;
    fs::remove(f.replay.fetched.at("vendor") / "Vendor.h");
    create_file(f.replay.fetched.at("vendor") / "Vendor.h", "int other(void);");
    rejects([&] { f.match(); },"Source files differ");
}

void reject_imported() {
    Fixture f;
    Fixture::mutate(f.normal,"root.json",[](Json &target) {
        target["compileDependencies"].push_back({{"id","Imported::Vendor"}});
    });
    rejects([&] { f.discover(); },"imported or abstract");
}

void reject_generated() {
    Fixture f;
    Fixture::mutate(f.normal,"root.json",[](Json &target) {
        target["sources"][0]["isGenerated"] = true;
    });
    rejects([&] { f.discover(); },"Generated input");
}

void reject_build_include() {
    Fixture f;
    Fixture::mutate(f.replay,"root.json",[&](Json &target) {
        target["compileGroups"][0]["includes"].push_back({{"path",f.replay.build.string()}});
    });
    rejects([&] { f.match(); },"Generated or noncanonical input");
}

void reject_symlink() {
    Fixture f;
    fs::create_symlink("Root.h",f.replay.source/"include/Alias.h");
    rejects([&] { f.match(); },"Noncanonical or non-regular");
}

void source_subdirectory() {
    Fixture f;
    for (const auto *value : {&f.normal, &f.replay}) {
        const auto root = value->fetched.at("vendor");
        const auto subdir = root / "cmake";
        fs::create_directory(subdir);
        fs::rename(root / "CMakeLists.txt", subdir / "CMakeLists.txt");
        Fixture::mutate(*value, "vendor.json", [&](Json &target) {
            target["paths"]["source"] = subdir.string();
            target["backtraceGraph"]["files"][0] = (subdir / "CMakeLists.txt").string();
            target["compileGroups"][0]["includes"][0]["path"] = (subdir / "..").string();
        });
    }
    FetchSubdirs subdirs;
    const auto roots = discover_resolved_fetch_sources(f.normal.configuration, f.normal.reply,
        f.normal.source, f.normal.build, f.normal.products, &subdirs);
    check(roots == f.normal.fetched && subdirs == FetchSubdirs{{"vendor","cmake"}},
          "Fetched root and declared CMake subdirectory were not distinguished");
    f.match();
    Strings defines;
    const auto fetched = prepare_fetchcontent({"vendor=SwiftPMFetchContent/vendor"},
        f.replay.source, f.replay.build, defines, {}, subdirs);
    check(fetched.size() == 1 && fetched[0].source == f.replay.fetched.at("vendor") &&
          fetched[0].cmake_source == f.replay.fetched.at("vendor") / "cmake",
          "Wrong staged source root or CMake source subdirectory");
    Strings local_defines;
    const auto local = prepare_fetchcontent({"vendor=SwiftPMFetchContent/vendor"},
        f.replay.source, f.replay.build, local_defines, {});
    check(local.size() == 1 && local[0].infer_source_subdir && !local[0].binary_only,
          "Explicit local source without a root CMakeLists must be checked against its evaluated target");
    rejects([&] { Strings fresh; prepare_fetchcontent({"vendor=SwiftPMFetchContent/vendor"},
        f.replay.source, f.replay.build, fresh, {}, {{"vendor","../cmake"}}); },
        "Invalid FetchContent source subdirectory");
    rejects([&] { Strings fresh; prepare_fetchcontent({"vendor=SwiftPMFetchContent/vendor"},
        f.replay.source, f.replay.build, fresh, {}, {{"vendor","/tmp"}}); },
        "Invalid FetchContent source subdirectory");
}

void nested_source_subdirectory() {
    Fixture f;
    for (const auto *value : {&f.normal, &f.replay}) {
        const auto root = value->fetched.at("vendor");
        const auto entry = root / "cmake";
        const auto target = entry / "lib";
        const auto build = value->build / "_deps/vendor-build/lib";
        fs::create_directories(target);
        fs::create_directories(build);
        fs::rename(root / "CMakeLists.txt", entry / "CMakeLists.txt");
        create_file(target / "CMakeLists.txt", "# nested target");
        Fixture::mutate(*value, "vendor.json", [&](Json &object) {
            object["paths"]["source"] = target.string();
            object["paths"]["build"] = build.string();
            object["backtraceGraph"]["files"][0] = (target / "CMakeLists.txt").string();
        });
    }
    FetchSubdirs subdirs;
    const auto roots = discover_resolved_fetch_sources(f.normal.configuration, f.normal.reply,
        f.normal.source, f.normal.build, f.normal.products, &subdirs);
    check(roots == f.normal.fetched && subdirs == FetchSubdirs{{"vendor","cmake"}},
          "Nested target did not recover the CMake entry directory");
    f.match();
    const auto bad = f.normal.build / "_deps/vendor-build/custom";
    fs::create_directory(bad);
    Fixture::mutate(f.normal, "vendor.json", [&](Json &target) {
        target["paths"]["build"] = bad.string();
    });
    rejects([&] { FetchSubdirs invalid; discover_resolved_fetch_sources(f.normal.configuration,
        f.normal.reply,f.normal.source,f.normal.build,f.normal.products,&invalid); },
        "Unsupported fetched target source or build location");
}

void configured_discovery() {
    Options options;
    options.multiple_products = true;
    options.auto_headers = true;
    options.defines = {"BUILD_TESTING=OFF", "CMAKE_BUILD_TYPE:STRING=SwiftPM",
                       "CMAKE_CXX_STANDARD=17", "CMAKE_POLICY_VERSION_MINIMUM=3.5"};
    options.omit = {"-fPIC"};
    check(can_infer_normal_fetchcontent(options,"source"),"User-selected configuration should be replayed");
    for (const auto &key : {"FETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER",
                           "CMAKE_PROJECT_TOP_LEVEL_INCLUDES=/tmp/probe",
                           "CMAKE_TOOLCHAIN_FILE=/tmp/toolchain", "CMAKE_TLS_VERIFY=OFF",
                           "_cmake2spm_normal_resolution=FALSE", "CMAKE_BUILD_TYPE=Release"}) {
        auto invalid = options;
        invalid.defines.push_back(key);
        check(!can_infer_normal_fetchcontent(invalid,"source"),"Conflicting CMake configuration was allowed");
    }
}

void reject_same_tree() {
    Fixture f;
    rejects([&] { require_matching_fetch_resolutions(f.normal,f.normal); },"independent configured");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "matching") matching();
        else if (name == "build_dependency_order") build_dependency_order();
        else if (name == "multiple_targets_one_source") multiple_targets_one_source();
        else if (name == "verified_git_source") verified_git_source();
        else if (name == "changed_graph") changed_graph();
        else if (name == "changed_link_site") changed_link_site();
        else if (name == "changed_source_tree") changed_source_tree();
        else if (name == "changed_fetched_tree") changed_fetched_tree();
        else if (name == "reject_imported") reject_imported();
        else if (name == "reject_generated") reject_generated();
        else if (name == "reject_build_include") reject_build_include();
        else if (name == "reject_symlink") reject_symlink();
        else if (name == "reject_same_tree") reject_same_tree();
        else if (name == "configured_discovery") configured_discovery();
        else if (name == "source_subdirectory") source_subdirectory();
        else if (name == "nested_source_subdirectory") nested_source_subdirectory();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
