#include "fetch_resolution.hpp"
#include "files.hpp"

#include <functional>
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
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
