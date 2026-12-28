#include "target_compilation.hpp"
#include "files.hpp"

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

struct Fixture {
    TempDirectory temporary;
    fs::path root=fs::canonical(temporary.path), build=root/"build", reply=build/"reply";
    Options options;
    std::string id="target", type="STATIC_LIBRARY", cxx_standard, executable_header_owner;
    std::optional<IosDestination> ios;
    VerifiedMacosToolchain toolchain;
    std::vector<FetchContentSource> fetched;
    std::map<std::string, Json> entries;
    std::map<std::string, BinaryMapping> binaries;
    std::map<fs::path, fs::path> staged_sources, exports;
    std::set<fs::path> approved_headers, used_generated_sources;
    std::vector<Json> public_interface_nodes;
    std::map<fs::path, std::set<std::string>> fetched_ids;
    fs::path fetch_generated_include, executable_header_root, system_sqlite_include;
    std::optional<std::size_t> executable_header_link_site;
    std::optional<InferredArchive> inferred_archive;
    std::set<std::string> c_dialects, converted_sources, edited_definitions, object_ids;
    bool fetch_generated_used_by_owner=false, executable_header_used=false, is_fetched=false;
    std::map<std::string, std::map<fs::path, bool>> public_binary_headers;
    std::map<std::string, std::set<fs::path>> public_implicit_xcframework_headers, verified_implicit_xcframework_headers;
    Json target;
    std::set<fs::path> required_prebuilt_headers, raw_bundle_headers, inherited_implicit_xcframework_headers;
    TargetBinaryLinks binary;
    std::map<fs::path, std::pair<std::size_t,bool>> inherited_binary_includes;
    std::map<fs::path, std::size_t> forwarded_raw_headers;
    std::map<fs::path, bool> mapped_includes;
    std::set<std::size_t> mapped_link_sites, fetch_link_sites;
    std::map<std::string, std::size_t> fetch_direct_link_sites;
    Target result;

    Fixture() {
        fs::create_directories(root/"include");
        fs::create_directories(root/"src");
        create_file(root/"src"/"value.c", "int value(void) { return 1; }\n");
        target = {
            {"sources", Json::array({Json{{"path","src/value.c"}}})},
            {"compileGroups", Json::array({Json{
                {"language","C"}, {"languageStandard", {{"standard","11"}}},
                {"compileCommandFragments", Json::array({Json{{"fragment","-std=c11"}}})},
                {"defines",Json::array({Json{{"define","FLAG=1"}}})},
                {"includes",Json::array({Json{{"path",(root/"include").string()}}})},
                {"sourceIndexes",Json::array({0})}
            }})}
        };
        options.headers = "include";
        result.name = "Library";
        result.headers = root/"include";
    }
    void analyze() {
        const CompilationContext context{
            options, root, root, build, reply, id, ios, toolchain, fetched, entries, binaries,
            staged_sources, exports, approved_headers, public_interface_nodes, fetched_ids,
            fetch_generated_include, executable_header_root, executable_header_owner, executable_header_link_site,
            inferred_archive, false, !fetched.empty(), false, false, [](const fs::path &, const char *) {}
        };
        CompilationState state{
            cxx_standard,c_dialects,converted_sources,edited_definitions,used_generated_sources,
            fetch_generated_used_by_owner,executable_header_used,public_binary_headers,
            public_implicit_xcframework_headers,verified_implicit_xcframework_headers
        };
        analyze_target_compilation(context, state, {
            target,id,type,false,is_fetched,is_fetched ? &fetched.front() : nullptr,object_ids,required_prebuilt_headers,raw_bundle_headers,binary,
            inherited_binary_includes,inherited_implicit_xcframework_headers,forwarded_raw_headers,
            system_sqlite_include,mapped_includes,mapped_link_sites,fetch_link_sites,fetch_direct_link_sites
        },result);
    }
};

void add_fetched_system_include(Fixture &f, bool published_system = true, std::size_t site = 7) {
    const auto source = f.root / "vendor";
    const auto headers = source / "include";
    fs::create_directories(headers);
    fs::create_directories(f.reply);
    f.options.multiple_products = true;
    f.fetched.push_back({source, f.build / "_deps/vendor-build", false});
    f.fetched_ids.emplace(source, std::set<std::string>{"vendor"});
    f.fetch_direct_link_sites.emplace("vendor", 7);
    f.entries.emplace("vendor", Json{{"jsonFile", "vendor.json"}});
    create_file(f.reply / "vendor.json", Json{{"interfaceIncludes", Json::array({
        Json{{"path", headers.string()}, {"isSystem", published_system}}})}}.dump());
    f.target["compileGroups"][0]["includes"].push_back(
        Json{{"path",headers.string()},{"isSystem",true},{"backtrace",site}});
}

void fetched_system_include() {
    Fixture f;
    add_fetched_system_include(f);
    f.options.treat_fetched_system_includes_as_normal = true;
    f.analyze();
    check(f.result.settings == Strings{R"(.headerSearchPath("vendor/include"))",
                                       R"(.define("FLAG", to: "1"))"},
          "Proven local system include was not emitted in order");
}

void same_source_system_providers() {
    Fixture f;
    add_fetched_system_include(f);
    f.options.treat_fetched_system_includes_as_normal = true;
    const auto source = f.root / "vendor";
    f.fetched_ids.at(source).insert("second");
    f.fetch_direct_link_sites.emplace("second", 7);
    f.entries.emplace("second", Json{{"jsonFile","second.json"}});
    create_file(f.reply / "second.json", read_reply(f.reply / "vendor.json").dump());
    f.analyze();
    check(f.result.settings == Strings{R"(.headerSearchPath("vendor/include"))",
                                      R"(.define("FLAG", to: "1"))"},
          "Identical verified SYSTEM directory should be emitted once for two same-source providers");
}

void same_source_directory_system(const std::string &mode) {
    Fixture f;
    add_fetched_system_include(f);
    f.options.treat_fetched_system_includes_as_normal = true;
    const auto origin = f.root / "vendor";
    f.is_fetched = true;
    f.fetched_ids.at(origin).insert(f.id);
    const auto own = origin / "own";
    fs::create_directories(own);
    create_file(own / "value.c","int value(void){return 1;}");
    create_file(origin / "CMakeLists.txt","# source-local include rule");
    create_file(f.root / "CMakeLists.txt","# unrelated include rule");
    f.target["sources"][0]["path"] = "vendor/own/value.c";
    f.target["compileGroups"][0]["includes"][0]["path"] = own.generic_string();
    f.result.headers = own;
    f.target["compileGroups"][0]["includes"][1]["backtrace"] = 0;
    f.target["interfaceIncludes"] = Json::array({Json{{"path",(origin/"include").generic_string()},{"isSystem",true}}});
    f.target["backtraceGraph"] = {{"commands",Json::array({"include_directories"})},
        {"files",Json::array({"vendor/CMakeLists.txt"})},
        {"nodes",Json::array({Json{{"command",0},{"file",0}}})}};
    if (mode == "fetched_system_same_source_wrong_file") f.target["backtraceGraph"]["files"][0] = "CMakeLists.txt";
    else if (mode == "fetched_system_same_source_wrong_command")
        f.target["backtraceGraph"]["commands"][0] = "add_library";
    else if (mode == "fetched_system_same_source_no_own_interface") f.target.erase("interfaceIncludes");
    else if (mode == "fetched_system_same_source_no_direct_peer") f.fetch_direct_link_sites.clear();
    if (mode != "fetched_system_same_source_directory") {
        rejects([&] { f.analyze(); }, "External or system include");
        return;
    }
    f.analyze();
    check(f.result.settings == Strings{R"(.headerSearchPath("vendor/include"))",
                                      R"(.define("FLAG", to: "1"))"},
          "Same-source directory SYSTEM proof was not retained");
}

void reject_fetched_system_include() {
    Fixture disabled;
    add_fetched_system_include(disabled);
    rejects([&] { disabled.analyze(); }, "External or system include");
    Fixture wrong_site;
    add_fetched_system_include(wrong_site, true, 8);
    wrong_site.options.treat_fetched_system_includes_as_normal = true;
    rejects([&] { wrong_site.analyze(); }, "External or system include");
    Fixture wrong_producer;
    add_fetched_system_include(wrong_producer, false);
    wrong_producer.options.treat_fetched_system_includes_as_normal = true;
    rejects([&] { wrong_producer.analyze(); }, "External or system include");
    Fixture order;
    add_fetched_system_include(order);
    order.options.treat_fetched_system_includes_as_normal = true;
    fs::create_directory(order.root / "other");
    order.target["compileGroups"][0]["includes"].push_back(
        Json{{"path",(order.root/"other").string()}});
    rejects([&] { order.analyze(); }, "ordinary-before-system");
    Fixture external;
    add_fetched_system_include(external);
    external.options.treat_fetched_system_includes_as_normal = true;
    TempDirectory another;
    external.target["compileGroups"][0]["includes"][1]["path"] = fs::canonical(another.path).string();
    rejects([&] { external.analyze(); }, "External or system include");
}

void compile_group() {
    Fixture f;
    f.options.narrow_target_path = true;
    f.analyze();
    check(f.result.sources == Strings{swift("src/value.c")}, "Incorrect compiler source");
    check(f.result.source_inputs == std::vector<fs::path>{"src/value.c"}, "Incorrect source inputs");
    check(f.result.settings == Strings{R"(.define("FLAG", to: "1"))"}, "Incorrect compile definition");
    check(f.c_dialects == std::set<std::string>{"c11"}, "Incorrect C dialect");
}

void unsupported_flags() {
    Fixture f;
    f.target["compileGroups"][0]["compileCommandFragments"][0]["fragment"] = "-std=c11 -funknown-test";
    rejects([&] { f.analyze(); }, "Unmapped compiler flags");
}

void missing_include() {
    Fixture f;
    f.target["compileGroups"][0]["includes"][0]["path"] = (f.root/"missing").string();
    rejects([&] { f.analyze(); }, "Include directory does not exist");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "compile_group") compile_group();
        else if (name == "unsupported_flags") unsupported_flags();
        else if (name == "missing_include") missing_include();
        else if (name == "fetched_system_include") fetched_system_include();
        else if (name == "reject_fetched_system_include") reject_fetched_system_include();
        else if (name == "same_source_system_providers") same_source_system_providers();
        else if (name.rfind("fetched_system_same_source_",0) == 0) same_source_directory_system(std::string(name));
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
