#include "compiler_metadata.hpp"
#include "compile_settings.hpp"
#include "native_linux_libraries.hpp"
#include "installed_threads_probe.hpp"
#include "target_compilation.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <iostream>
#include <fstream>
#if defined(__linux__)
#include <features.h>
#endif
#include <stdexcept>
#include <tuple>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *reason) {
    if (!condition) throw std::runtime_error(reason);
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

void dialects() {
    Strings flags{"-Wall", "-std=gnu++17", "-Werror"};
    validate_compile_standard(true, "17", "SDK");
    check(consume_compile_standard(flags, true, "17", "SDK") == "gnucxx17", "GNU C++17 not preserved");
    check(flags == Strings{"-Wall", "-Werror"}, "non-standard flags changed");
    flags = {"-std=c18"};
    check(consume_compile_standard(flags, false, "17", "SDK") == "c17" && flags.empty(), "ISO C17 alias not mapped");
    flags = {"-std=gnu89"};
    check(consume_compile_standard(flags, false, "90", "SDK") == "gnu90" && flags.empty(), "GNU C90 alias not mapped");
    flags = {"-Wall"};
    check(consume_compile_standard(flags, false, "", "SDK").empty() && flags == Strings{"-Wall"},
          "implicit C standard was changed");
}

void implicit_cxx(std::string_view which) {
    TempDirectory temp;
    const auto build = fs::canonical(temp.path);
    const auto reply = build / ".cmake/api/v1/reply";
    const auto compiler = build / "compiler";
    const auto report = build / "CMakeFiles/4.5.1/CMakeCXXCompiler.cmake";
    fs::create_directories(reply);
    fs::create_directories(report.parent_path());
    create_file(compiler, "fixture");
    Json entry{{"language", "CXX"}, {"compiler", {{"path", compiler.string()}, {"id","GNU"}, {"version","14.2.0"}}}};
    if (which == "implicit_mismatch") entry["compiler"]["version"] = "99.0";
    auto entries = Json::array({entry});
    if (which == "implicit_duplicate") entries.push_back(entry);
    create_file(reply / "index-fixture.json", Json{
        {"cmake", {{"version", {{"string","4.5.1"}}}}},
        {"reply", {{"toolchains-v1", {{"jsonFile","toolchains-v1-fixture.json"}}}}}}.dump());
    create_file(reply / "toolchains-v1-fixture.json", Json{{"version",{{"major",1}}},{"toolchains",entries}}.dump());
    if (which != "implicit_missing") {
        const std::string mode = which == "implicit_iso" ? "OFF" : "ON";
        const std::string standard = which == "implicit_unsupported" ? "23" : "17";
        const auto setting = [](std::string key, std::string value) {
            return "set(" + key + " " + '"' + value + '"' + ")\n";
        };
        create_file(report, setting("CMAKE_CXX_COMPILER", compiler.string()) +
            setting("CMAKE_CXX_COMPILER_ID", "GNU") +
            setting("CMAKE_CXX_COMPILER_VERSION", "14.2.0") +
            setting("CMAKE_CXX_COMPILER_ARG1", which == "implicit_arg" ? "-std=c++20" : "") +
            setting("CMAKE_CXX_COMPILER_WRAPPER", "") +
            setting("CMAKE_CXX_STANDARD_COMPUTED_DEFAULT", standard) +
            setting("CMAKE_CXX_EXTENSIONS_COMPUTED_DEFAULT", mode));
    }
    const auto dialect = read_implicit_cxx_dialect(build);
    if (which == "implicit_gnu") check(dialect && *dialect == "gnucxx17", "GNU default not preserved");
    else if (which == "implicit_iso") check(dialect && *dialect == "cxx17", "ISO default not preserved");
    else check(!dialect, "unsupported or ambiguous compiler evidence accepted");
}

void native_threads_link() {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__)) && defined(__GLIBC__)
#if __GLIBC_PREREQ(2,34)
    TempDirectory temp;
    const auto root = fs::canonical(temp.path) / "source", build = root.parent_path() / "build";
    fs::create_directory(root);
    create_file(root / "CMakeLists.txt", R"cmake(cmake_minimum_required(VERSION 4.5)
project(TestThreads LANGUAGES CXX)
find_package(Threads REQUIRED)
add_library(Worker STATIC worker.cpp)
option(PRIVATE_THREADS "Use a private link" OFF)
if(PRIVATE_THREADS)
    target_link_libraries(Worker PRIVATE Threads::Threads)
else()
    target_link_libraries(Worker PUBLIC Threads::Threads)
endif()
option(THREAD_MATH "Link native math too" OFF)
if(THREAD_MATH)
    target_link_libraries(Worker PRIVATE m)
endif()
option(THREAD_REALTIME "Link native realtime and pthread too" OFF)
if(THREAD_REALTIME)
    target_link_libraries(Worker PRIVATE rt)
    target_link_libraries(Worker PRIVATE pthread)
endif()
add_library(Unused INTERFACE)
)cmake");
    create_file(root / "worker.cpp", "#include <thread>\nint answer() { std::thread t([]{}); t.join(); return 42; }\n");
    configure(root,build,{"CMAKE_BUILD_TYPE=SwiftPM"},true);
    const auto load = [&](const fs::path &directory) {
        const auto reply = directory / ".cmake/api/v1/reply";
        auto configuration = read_configuration(reply,"SwiftPM",nullptr,"native Threads");
        auto owner = read_reply(reply_file(reply,configuration.at("targets").at(0)));
        for (const auto &entry : configuration.at("abstractTargets"))
            if (entry.at("name") == "Threads::Threads")
                return std::make_tuple(configuration,owner,entry,read_reply(reply_file(reply,entry)));
        throw std::runtime_error("Missing built-in Threads target");
    };
    const auto [configuration,owner,entry,imported] = load(build);
    const auto link = owner.at("linkLibraries").at(0);
    const auto verify = [&](const Json &target, const Json &dependency, const Json &edge) {
        return verify_native_libc_threads_link(configuration,target,entry,dependency,edge,root,build);
    };
    check(verify(owner,imported,link), "Proven native glibc Threads link rejected");
    const auto reply = build / ".cmake/api/v1/reply";
    const auto projected = native_threads_source_layout_view(configuration,owner,reply,root,build);
    for (const auto *key : {"linkLibraries","interfaceLinkLibraries","compileDependencies","interfaceCompileDependencies"})
        check(!populated(projected,key) && populated(owner,key), "Proven empty link projection changed the original or left an edge");
    check(projected.at("compileGroups") == owner.at("compileGroups"), "Projection changed compile settings");
    auto changed = imported;
    changed["interfaceDefines"] = Json::array({{{"define","THREADS_SPECIAL"}}});
    check(!verify(owner,changed,link), "Imported usage requirement lost");
    changed = imported;
    changed["backtraceGraph"]["files"][0] = "FindThreads.cmake";
    check(!verify(owner,changed,link), "Non-builtin FindThreads accepted");
    changed = owner;
    changed["compileGroups"][0]["defines"] = Json::array({{{"define","THREADS_SPECIAL"},{"backtrace",link.at("backtrace")}}});
    check(!verify(changed,imported,link), "Compile usage inherited at Threads link site accepted");
    check(native_threads_source_layout_view(configuration,changed,reply,root,build) == changed,
          "Unproven native link was projected away");
    changed = owner;
    auto wrong = link;
    wrong["backtrace"] = 0;
    changed["interfaceCompileDependencies"] = Json::array({wrong});
    check(!verify(changed,imported,link), "Unmatched PUBLIC edge accepted");
    const auto private_build = root.parent_path() / "private";
    configure(root,private_build,{"CMAKE_BUILD_TYPE=SwiftPM","PRIVATE_THREADS=ON"},true);
    const auto [private_config,private_owner,private_entry,private_imported] = load(private_build);
    check(!populated(private_owner,"interfaceCompileDependencies") &&
          verify_native_libc_threads_link(private_config,private_owner,private_entry,private_imported,
              private_owner.at("linkLibraries").at(0),root,private_build),
          "Proven native PRIVATE Threads link rejected");
    auto indirect = link;
    indirect["fromDependency"] = true;
    check(!verify(owner,imported,indirect), "Forwarded Threads edge accepted");
    const auto math_build = root.parent_path() / "math";
    configure(root,math_build,{"CMAKE_BUILD_TYPE=SwiftPM","PRIVATE_THREADS=ON","THREAD_MATH=ON"},true);
    const auto [math_config,math_owner,math_entry,math_imported] = load(math_build);
    const auto math_link = math_owner.at("linkLibraries").at(0);
    check(verify_native_libc_threads_link(math_config,math_owner,math_entry,math_imported,math_link,root,math_build),
          "Proven native Threads and math link rejected");
    auto wrong_math = math_owner;
    wrong_math["linkLibraries"][1]["fragment"] = "unknown";
    wrong_math["interfaceLinkLibraries"][1]["fragment"] = "unknown";
    check(!verify_native_libc_threads_link(math_config,wrong_math,math_entry,math_imported,math_link,root,math_build),
          "Unproven additional native link accepted");
    const auto realtime_build = root.parent_path() / "realtime";
    configure(root,realtime_build,{"CMAKE_BUILD_TYPE=SwiftPM","PRIVATE_THREADS=ON","THREAD_REALTIME=ON"},true);
    const auto [rt_config,rt_owner,rt_entry,rt_imported] = load(realtime_build);
    const auto rt_link = rt_owner.at("linkLibraries").at(0);
    const auto rt_verify = [&](const Json &candidate) {
        return verify_native_libc_threads_link(rt_config,candidate,rt_entry,rt_imported,rt_link,root,realtime_build);
    };
    check(rt_verify(rt_owner), "Proven native Threads, pthread and realtime links rejected");
    auto rt_bad = rt_owner;
    rt_bad["linkLibraries"][2]["fragment"] = "-lrt";
    rt_bad["interfaceLinkLibraries"][2]["fragment"] = "-lrt";
    check(!rt_verify(rt_bad), "Duplicate native realtime link spelling accepted");
    rt_bad = rt_owner;
    rt_bad["linkLibraries"][1]["fragment"] = "unknown";
    rt_bad["interfaceLinkLibraries"][1]["fragment"] = "unknown";
    check(!rt_verify(rt_bad), "Unproven native companion link accepted");
    const auto nested_root = root.parent_path() / "nested";
    const auto nested_build = root.parent_path() / "nested-build";
    fs::create_directories(nested_root / "src");
    create_file(nested_root / "CMakeLists.txt", "cmake_minimum_required(VERSION 4.5)\nproject(Nested LANGUAGES CXX)\nfind_package(Threads REQUIRED)\nadd_subdirectory(src)\n");
    create_file(nested_root / "src/CMakeLists.txt", "add_library(Worker STATIC worker.cpp)\ntarget_link_libraries(Worker PRIVATE Threads::Threads)\n");
    create_file(nested_root / "src/worker.cpp", "int answer() { return 42; }\n");
    configure(nested_root,nested_build,{"CMAKE_BUILD_TYPE=SwiftPM"},true);
    const auto [nested_config,nested_owner,nested_entry,nested_imported] = load(nested_build);
    const auto nested_link = nested_owner.at("linkLibraries").at(0);
    check(verify_native_libc_threads_link(nested_config,nested_owner,nested_entry,nested_imported,nested_link,nested_root,nested_build),
          "Root FindThreads direct child linkage rejected");
    auto bad_config = nested_config;
    bad_config["directories"][1]["parentIndex"] = 1;
    check(!verify_native_libc_threads_link(bad_config,nested_owner,nested_entry,nested_imported,nested_link,nested_root,nested_build),
          "Unproven imported directory visibility accepted");
    auto bad_owner = nested_owner;
    bad_owner["backtraceGraph"]["files"][0] = "CMakeLists.txt";
    check(!verify_native_libc_threads_link(nested_config,bad_owner,nested_entry,nested_imported,nested_link,nested_root,nested_build),
          "Wrong child linkage site accepted");
    const auto multi_root = root.parent_path() / "multi";
    const auto multi_build = root.parent_path() / "multi-build";
    fs::create_directory(multi_root);
    create_file(multi_root / "CMakeLists.txt",
        "cmake_minimum_required(VERSION 4.5)\nproject(Multi LANGUAGES CXX)\nfind_package(Threads REQUIRED)\n"
        "add_library(WorkerA STATIC a.cpp)\ntarget_link_libraries(WorkerA PRIVATE Threads::Threads)\n"
        "add_library(WorkerB STATIC b.cpp)\ntarget_link_libraries(WorkerB PUBLIC Threads::Threads)\n");
    create_file(multi_root / "a.cpp", "int a() { return 19; }\n");
    create_file(multi_root / "b.cpp", "int b() { return 23; }\n");
    configure(multi_root,multi_build,{"CMAKE_BUILD_TYPE=SwiftPM"},true);
    const auto multi_reply = multi_build / ".cmake/api/v1/reply";
    const auto multi_config = read_configuration(multi_reply,"SwiftPM",nullptr,"native Threads");
    const auto &shared_entry = multi_config.at("abstractTargets").at(0);
    const auto shared_import = read_reply(reply_file(multi_reply,shared_entry));
    for (std::size_t index=0; index<2; ++index) {
        const auto &target_entry = multi_config.at("targets").at(index);
        const auto target = read_reply(reply_file(multi_reply,target_entry));
        const auto edge = target.at("linkLibraries").at(0);
        check(verify_native_libc_threads_link(multi_config,target,shared_entry,shared_import,edge,multi_root,multi_build),
              "Independent selected root's native Threads link rejected");
        auto missing = multi_config;
        missing["directories"][0]["targetIndexes"].erase(index);
        check(!verify_native_libc_threads_link(missing,target,shared_entry,shared_import,edge,multi_root,multi_build),
              "Unproven owner ordinal accepted");
        auto duplicate = multi_config;
        duplicate["targets"].push_back(target_entry);
        check(!verify_native_libc_threads_link(duplicate,target,shared_entry,shared_import,edge,multi_root,multi_build),
              "Duplicate owner identity accepted");
    }
    {
        std::ofstream append(multi_root / "CMakeLists.txt",std::ios::app);
        append << "target_link_libraries(WorkerB PRIVATE WorkerA)\n";
    }
    const auto graph_build = root.parent_path() / "nonleaf";
    configure(multi_root,graph_build,{"CMAKE_BUILD_TYPE=SwiftPM"},true);
    const auto graph_reply = graph_build / ".cmake/api/v1/reply";
    const auto graph_config = read_configuration(graph_reply,"SwiftPM",nullptr,"native Threads");
    const auto &graph_entry = graph_config.at("abstractTargets").at(0);
    const auto graph_import = read_reply(reply_file(graph_reply,graph_entry));
    const auto graph_owner = read_reply(reply_file(graph_reply,graph_config.at("targets").at(1)));
    const auto graph_edge = graph_owner.at("linkLibraries").at(0);
    check(graph_edge.at("id") == graph_import.at("id") &&
          verify_native_libc_threads_link(graph_config,graph_owner,graph_entry,graph_import,graph_edge,multi_root,graph_build),
          "Direct Threads dependency alongside source link rejected");
    const auto graph_view = native_threads_source_layout_view(graph_config,graph_owner,graph_reply,multi_root,graph_build);
    check(graph_view.at("linkLibraries").size() == 1 && graph_view.at("dependencies") == graph_owner.at("dependencies"),
          "Projection dropped a real source edge");
    auto graph_bad = graph_owner;
    graph_bad["dependencies"] = Json::array();
    check(!verify_native_libc_threads_link(graph_config,graph_bad,graph_entry,graph_import,graph_edge,multi_root,graph_build),
          "Unmatched source build edge accepted");
    graph_bad = graph_owner;
    for (const auto *key : {"linkLibraries","interfaceLinkLibraries","compileDependencies","dependencies"})
        for (auto &item : graph_bad.at(key))
            if (item.at("id") != graph_edge.at("id")) item["backtrace"] = graph_edge.at("backtrace");
    check(!verify_native_libc_threads_link(graph_config,graph_bad,graph_entry,graph_import,graph_edge,multi_root,graph_build),
          "Shared Threads/source usage site accepted");
    {
        std::ofstream append(multi_root / "CMakeLists.txt",std::ios::app);
        append << "add_library(WorkerC STATIC c.cpp)\n"
                  "target_link_libraries(WorkerC PRIVATE WorkerB)\n"
                  "target_link_libraries(WorkerC PRIVATE Threads::Threads)\n";
    }
    create_file(multi_root / "c.cpp", "int c() { return 43; }\n");
    const auto deep_build = root.parent_path() / "deep";
    configure(multi_root,deep_build,{"CMAKE_BUILD_TYPE=SwiftPM"},true);
    const auto deep_reply = deep_build / ".cmake/api/v1/reply";
    const auto deep_config = read_configuration(deep_reply,"SwiftPM",nullptr,"native Threads");
    const auto &deep_entry = deep_config.at("abstractTargets").at(0);
    const auto deep_import = read_reply(reply_file(deep_reply,deep_entry));
    const auto deep_owner = read_reply(reply_file(deep_reply,deep_config.at("targets").at(2)));
    const auto deep_edge = deep_owner.at("linkLibraries").at(1);
    const auto deep_verify = [&](const Json &candidate) {
        return verify_native_libc_threads_link(deep_config,candidate,deep_entry,deep_import,deep_edge,multi_root,deep_build);
    };
    check(deep_owner.at("name") == "WorkerC" && deep_edge.at("id") == deep_import.at("id") &&
          deep_owner.at("dependencies").size() == 2 && deep_verify(deep_owner),
          "Verified transitive source build dependencies rejected");
    const auto deep_view = native_threads_source_layout_view(deep_config,deep_owner,deep_reply,multi_root,deep_build);
    check(deep_view.at("linkLibraries").size() == 1 && deep_view.at("dependencies") == deep_owner.at("dependencies"),
          "Native link projection lost a transitive source build dependency");
    auto deep_bad = deep_owner;
    deep_bad["dependencies"].erase(0);
    check(!deep_verify(deep_bad), "Missing transitive build dependency accepted");
    deep_bad = deep_owner;
    deep_bad["dependencies"].at(0)["backtrace"] = deep_edge.at("backtrace");
    check(!deep_verify(deep_bad), "Unproven transitive build dependency provenance accepted");
    deep_bad = deep_owner;
    deep_bad["dependencies"].push_back(deep_bad["dependencies"].at(0));
    check(!deep_verify(deep_bad), "Duplicate source build dependency accepted");
    const auto preseed = root.parent_path() / "preseed";
    configure(root,preseed,{"CMAKE_BUILD_TYPE=SwiftPM","CMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"},true);
    const auto [fake_config,fake_owner,fake_entry,fake_imported] = load(preseed);
    check(!verify_native_libc_threads_link(fake_config,fake_owner,fake_entry,fake_imported,
          fake_owner.at("linkLibraries").at(0),root,preseed), "Preseeded cache without executable proof accepted");
#endif
#else
    check(!verified_linux_libc_threads_probe({},{},"CXX"), "Non-Linux thread probe accepted");
#endif
}

void native_linux_links() {
    const Json pthread{{"fragment","pthread"},{"backtrace",0}}, realtime{{"fragment","-lrt"},{"backtrace",0}};
    Json target{{"type","STATIC_LIBRARY"},{"compileGroups",Json::array({{{"language","C"}}})},
                {"linkLibraries",Json::array({pthread,realtime})},{"interfaceLinkLibraries",Json::array({pthread,realtime})},
                {"backtraceGraph",{{"commands",Json::array({"target_link_libraries"})},
                                   {"nodes",Json::array({{{"command",0}}})}}}};
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    TempDirectory temp;
    const auto build = fs::canonical(temp.path), reply = build / ".cmake/api/v1/reply",
               compiler = build / "compiler", report = build / "CMakeFiles/4.5.1/CMakeSystem.cmake";
    const std::string arch =
#if defined(__x86_64__)
        "x86_64";
#else
        "aarch64";
#endif
    fs::create_directories(reply);
    fs::create_directories(report.parent_path());
    fs::create_directories(build / "custom");
    create_file(compiler,"fixture");
    const auto setting = [](const std::string &key,const std::string &value) {
        return "set(" + key + " \"" + value + "\")\n";
    };
    const auto native = setting("CMAKE_HOST_SYSTEM_NAME","Linux") + setting("CMAKE_HOST_SYSTEM_PROCESSOR",arch) +
        setting("CMAKE_SYSTEM_NAME","Linux") + setting("CMAKE_SYSTEM_PROCESSOR",arch);
    create_file(report,native + setting("CMAKE_CROSSCOMPILING","FALSE"));
    create_file(build / "CMakeCache.txt","# fixture");
    create_file(reply / "index-fixture.json",Json{{"cmake",{{"version",{{"string","4.5.1"}}}}},
                 {"reply",{{"toolchains-v1",{{"jsonFile","toolchains-fixture.json"}}}}}}.dump());
    const auto lib = fs::canonical("/usr/lib"), multiarch = lib / (arch + "-linux-gnu");
    Json paths = Json::array();
    if (fs::is_directory(multiarch)) paths.push_back(multiarch.generic_string());
    paths.push_back(lib.generic_string());
    const auto write_driver = [&] {
        const Json driver{{"language","C"},{"compiler",{{"path",compiler.generic_string()},{"id","GNU"},
                          {"version","14.2.0"},{"implicit",{{"linkDirectories",paths}}}}}};
        fs::remove(reply / "toolchains-fixture.json");
        create_file(reply / "toolchains-fixture.json",Json{{"version",{{"major",1}}},{"toolchains",Json::array({driver})}}.dump());
    };
    write_driver();
    check(verified_linux_system_link(target,pthread,build) && verified_linux_system_link(target,realtime,build),
          "Verified native Linux pthread/rt links rejected");
    target["interfaceLinkLibraries"].erase(0);
    check(!verified_linux_system_link(target,pthread,build),"Unproven interface link accepted");
    target["interfaceLinkLibraries"].insert(target["interfaceLinkLibraries"].begin(),pthread);
    target["backtraceGraph"]["commands"][0] = "link_libraries";
    check(!verified_linux_system_link(target,pthread,build),"Indirect link accepted");
    target["backtraceGraph"]["commands"][0] = "target_link_libraries";
    create_file(build / "custom/libpthread.a","!<arch>\n");
    paths.insert(paths.begin(),(build / "custom").generic_string());
    write_driver();
    check(!verified_linux_system_link(target,pthread,build),"Custom pthread search result accepted");
    paths.erase(0);
    write_driver();
    fs::remove(report);
    create_file(report,native + setting("CMAKE_CROSSCOMPILING","TRUE"));
    check(!verified_linux_system_link(target,realtime,build),"Cross-compiler accepted");
#else
    check(!verified_linux_system_link(target,pthread,{}),"Non-Linux pthread mapping accepted");
#endif
}

void native_raw_zlib_link() {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    TempDirectory temp;
    const auto root = fs::canonical(temp.path), source = root / "source", build = root / "build";
    fs::create_directory(source);
    create_file(source / "CMakeLists.txt", R"cmake(
cmake_minimum_required(VERSION 4.5)
project(RawZlib LANGUAGES C)
find_package(ZLIB REQUIRED MODULE)
add_library(RawZlib STATIC raw.c)
get_target_property(zlib_file ZLIB::ZLIB IMPORTED_LOCATION_RELEASE)
target_link_libraries(RawZlib PRIVATE "${zlib_file}")
)cmake");
    create_file(source / "raw.c", "#include <zlib.h>\nunsigned long raw(void) { return adler32(0, 0, 0); }\n");
    configure(source, build, {"CMAKE_BUILD_TYPE=SwiftPM"}, true);
    const auto reply = build / ".cmake/api/v1/reply";
    const auto config = read_configuration(reply, "SwiftPM");
    const auto entry = std::find_if(config.at("targets").begin(), config.at("targets").end(),
        [](const Json &candidate) { return candidate.at("name") == "RawZlib"; });
    check(entry != config.at("targets").end(), "Real raw zlib target missing");
    const auto target = read_reply(reply_file(reply, *entry));
    const auto edge = target.at("linkLibraries").at(0);
    check(verified_linux_raw_zlib_link(target, edge, build), "Real native libz.so path rejected");
    auto bad = target;
    bad["interfaceLinkLibraries"].erase(0);
    check(!verified_linux_raw_zlib_link(bad, edge, build), "Missing link interface accepted");
    bad = target;
    bad["linkLibraries"].push_back(edge);
    check(!verified_linux_raw_zlib_link(bad, edge, build), "Duplicate link accepted");
    bad = target;
    auto forwarded = edge; forwarded["fromDependency"] = "wrapper";
    bad["linkLibraries"][0] = bad["interfaceLinkLibraries"][0] = forwarded;
    check(!verified_linux_raw_zlib_link(bad, forwarded, build), "Forwarded raw library accepted");
    bad = target;
    bad["compileGroups"][0]["compileCommandFragments"].push_back(Json{{"fragment", "--sysroot=/alternate"}});
    check(!verified_linux_raw_zlib_link(bad, edge, build), "Custom compiler search path accepted");
    bad = target;
    bad["linkOptions"] = Json::array({Json{{"fragment", "-L/alternate"}}});
    check(!verified_linux_raw_zlib_link(bad, edge, build), "Custom linker search path accepted");
    const auto alias = root / "libz.so";
    fs::create_symlink(edge.at("fragment").get<std::string>(), alias);
    bad = target;
    auto outside = edge; outside["fragment"] = alias.string();
    bad["linkLibraries"][0] = bad["interfaceLinkLibraries"][0] = outside;
    check(!verified_linux_raw_zlib_link(bad, outside, build), "Outside alias to native library accepted");
    fs::remove(alias);
    fs::copy_file(fs::canonical(edge.at("fragment").get<std::string>()), alias);
    check(!verified_linux_raw_zlib_link(bad, outside, build), "Copied native library outside native search accepted");
    const auto model = read_file_api_index(reply);
    const auto toolchain_file = reply_file(reply, model.at("reply").at("toolchains-v1"));
    auto toolchains = read_reply(toolchain_file);
    for (auto &toolchain : toolchains.at("toolchains")) {
        if (toolchain.at("language") != "C") continue;
        auto &dirs = toolchain["compiler"]["implicit"]["linkDirectories"];
        dirs.insert(dirs.begin(), root.string());
    }
    fs::remove(toolchain_file);
    create_file(toolchain_file, toolchains.dump());
    check(!verified_linux_raw_zlib_link(target, edge, build), "Custom first linker search result accepted");
#else
    check(!verified_linux_raw_zlib_link({}, {}, {}), "Non-Linux raw zlib mapping accepted");
#endif
}

void native_math(std::string_view which) {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    TempDirectory temp;
    const auto build = fs::canonical(temp.path);
    const auto reply = build / ".cmake/api/v1/reply";
    const auto compiler = build / "compiler";
    const std::string arch =
#if defined(__x86_64__)
        "x86_64";
#else
        "aarch64";
#endif
    const auto report = build / "CMakeFiles/4.5.1/CMakeSystem.cmake";
    fs::create_directories(reply);
    fs::create_directories(report.parent_path());
    create_file(compiler, "fixture");
    const auto setting = [](std::string key, std::string value) {
        return "set(" + key + " " + '"' + value + '"' + ")\n";
    };
    create_file(report, setting("CMAKE_SYSTEM_NAME", "Linux") +
        setting("CMAKE_SYSTEM_PROCESSOR", arch) +
        setting("CMAKE_CROSSCOMPILING", which == "native_math_cross" ? "TRUE" : "FALSE"));
    create_file(build / "CMakeCache.txt",
        which == "native_math_sysroot" ? "CMAKE_SYSROOT:PATH=/custom/sdk\n" : "");
    const auto lib = fs::canonical("/usr/lib");
    const auto system_dir = fs::is_regular_file(lib / (arch + "-linux-gnu") / "libm.so")
        ? lib / (arch + "-linux-gnu") : lib;
    Json directories = Json::array({system_dir.string()});
    if (which == "native_math_custom" || which == "native_math_static") {
        fs::create_directory(build / "custom");
        create_file(build / "custom" / (which == "native_math_static" ? "libm.a" : "libm.so"), "fixture");
        directories.insert(directories.begin(), (build / "custom").string());
    }
    Json libs = Json::array({"stdc++", "gcc_s", "c"});
    if (which != "native_math_absent") libs.push_back("m");
    Json entry{{"language", "CXX"}, {"compiler", {
        {"path", compiler.string()}, {"id","GNU"}, {"version","14.2.0"},
        {"implicit", {{"linkLibraries", libs}, {"linkDirectories", directories}}}}}};
    create_file(reply / "index-fixture.json", Json{
        {"cmake", {{"version", {{"string","4.5.1"}}}}},
        {"reply", {{"toolchains-v1", {{"jsonFile","toolchains-v1-fixture.json"}}}}}}.dump());
    auto toolchains = which == "native_math_c_only" ? Json::array() : Json::array({entry});
    create_file(reply / "toolchains-v1-fixture.json", Json{{"version",{{"major",1}}},{"toolchains",toolchains}}.dump());
    if (which == "native_math_found") check(read_native_implicit_cxx_math(build), "Expected native implicit libm");
    else if (which == "native_math_absent" || which == "native_math_c_only")
        check(!read_native_implicit_cxx_math(build), "Missing C++ math library must not be inferred");
    else rejects([&] { (void)read_native_implicit_cxx_math(build); }, "ordinary native GNU/Linux C++ toolchain");
#else
    (void)which;
    check(!read_native_implicit_cxx_math({}), "Linux-specific implicit math is not added on Apple");
#endif
}

void rejected_dialects() {
    rejects([] { validate_compile_standard(true, "23", "SDK"); }, "Expected a C++11");
    rejects([] { validate_compile_standard(false, "23", "SDK"); }, "only supported explicit C standards");
    rejects([] {
        Strings flags{"-std=c++17", "-std=gnu++17"};
        consume_compile_standard(flags, true, "17", "SDK");
    }, "conflicting ISO and GNU dialects");
    rejects([] {
        Strings flags{"-std=gnu11"};
        consume_compile_standard(flags, false, "17", "SDK");
    }, "different C standard");
}

void flag_filtering() {
    Strings flags{"-Wall", "-DLEVEL=3", "-g", "-D", "-Ofast", "-ffast-math", "-Wp,-DX=2"};
    Strings definitions{"READY"};
    consume_definition_flags(flags, definitions);
    check(definitions == Strings{"READY", "LEVEL=3"}, "attached -D flags not extracted");
    check(unmapped_compile_flags(flags, {}, false) == flags, "unrequested omission");
    const Strings diagnostics{"-Wimplicit-fallthrough", "-Wmissing-field-initializers",
                              "-Wmissing-prototypes", "-Wundef", "-Wvla",
                              "-Waggregate-return", "-Wcast-align", "-Wdouble-promotion", "-Wfloat-equal",
                              "-Wformat-security", "-Winit-self", "-Wjump-misses-init", "-Wlogical-op",
                              "-Wmissing-braces", "-Wmissing-format-attribute", "-Wmissing-include-dirs",
                              "-Wnested-externs", "-Wno-coverage-mismatch", "-Wold-style-definition",
                              "-Wpacked", "-Wredundant-decls", "-Wstrict-overflow", "-Wtrampolines",
                              "-Wunreachable-code", "-Wunused", "-Wvariadic-macros", "-Wimplicit-fallthrough=3",
                              "-Werror=implicit-int", "-Werror=implicit-function-declaration", "-fdiagnostics-color=always",
                              "-Wno-format-extra-args", "-Wno-array-bounds"};
    check(unmapped_compile_flags(diagnostics, {}, false) == diagnostics,
          "diagnostics were dropped without opt-in");
    check(unmapped_compile_flags(diagnostics, {}, true).empty(),
          "recognized diagnostic flags were not omitted");
    check(unmapped_compile_flags({"-Wunknown-custom", "-Wl,-z,now", "-fno-strict-aliasing"}, {}, true) ==
          Strings{"-Wunknown-custom", "-Wl,-z,now", "-fno-strict-aliasing"},
          "unrecognized or semantic flags were dropped");
    check(unmapped_compile_flags(flags, {"-D"}, true) == Strings{"-Ofast", "-ffast-math", "-Wp,-DX=2"},
          "semantic or forwarding flags were omitted");
}

void preserved_flags() {
    Strings flags{"-fvisibility=hidden", "-Wall", "-fno-strict-aliasing"};
    check(consume_preserved_compiler_flags(flags, {"-fno-strict-aliasing", "-fvisibility=hidden"}, {}) ==
          Strings{"-fvisibility=hidden", "-fno-strict-aliasing"} && flags == Strings{"-Wall"},
          "Preserved flags must follow the evaluated command order");
    const auto reject = [](Strings flags, Strings requested, Strings omitted, std::string_view expected) {
        rejects([&] { consume_preserved_compiler_flags(flags, requested, omitted); }, expected);
    };
    reject({"-I/tmp/x"}, {"-I/tmp/x"}, {}, "Unsupported");
    reject({"-Wall"}, {"-fno-strict-aliasing"}, {}, "not evaluated");
    reject({"-fno-strict-aliasing"}, {"-fno-strict-aliasing", "-fno-strict-aliasing"}, {}, "Duplicate");
    reject({"-fno-strict-aliasing"}, {"-fno-strict-aliasing"}, {"-fno-strict-aliasing"}, "omitted");
    reject({"-fno-strict-aliasing", "-fstrict-aliasing"}, {"-fno-strict-aliasing"}, {}, "Conflicting");
    reject({"-fvisibility=hidden", "-fvisibility=default"}, {"-fvisibility=hidden"}, {}, "Conflicting");
    reject({"-fvisibility=hidden", "-fvisibility=hidden"}, {"-fvisibility=hidden"}, {}, "Duplicate evaluated");
}

void definitions() {
    std::set<std::string> used;
    const CompileDefinitionEdits edits{{"DATA_PATH", R"("data/presets")"}, {"HIDE", std::nullopt},
                                      {"MISSING", "7"}};
    const auto values = render_compile_definitions(
        {"LEVEL=3", "LEVEL=3", "DATA_PATH=\"/temporary/data\"", "HIDE=1", "READY"}, edits, "SDK", used);
    check(values == Strings{R"(.define("LEVEL", to: "3"))", R"(.define("DATA_PATH", to: "\"data/presets\""))",
                            R"(.define("READY"))"}, "definition values or order changed");
    check(used == std::set<std::string>{"DATA_PATH", "HIDE"}, "unmatched edits counted as applied");
}

void rejected_definitions() {
    std::set<std::string> used;
    rejects([&] { render_compile_definitions({"DUP=1", "DUP=2"}, {{"DUP", "3"}}, "SDK", used); },
            "Conflicting definitions for macro: DUP");
    rejects([&] { render_compile_definitions({"not-valid=1"}, {}, "SDK", used); }, "Invalid macro");
    rejects([&] { render_compile_definitions({"PATH=1"}, {{"PATH", R"("/absolute")"}}, "SDK", used); },
            "Unsupported value for compile definition PATH in target SDK.");
}

void library_source_filenames() {
    for (const auto *path : {"main.c", "src/Main.c", "Main.cpp", "MAIN.cc", "nested/main.cxx"})
        rejects([&] { validate_swiftpm_source_filename(path, false, "Library"); },
                std::string("SwiftPM treats ") + path + " as an executable source in CMake library target Library");
    for (const auto *path : {"main.other.c", "library_main.c", "main/library.c", "othermain.cpp"})
        validate_swiftpm_source_filename(path, false, "Library");
    validate_swiftpm_source_filename("src/main.c", true, "Tool");
    validate_swiftpm_source_filename("Main.cpp", true, "Tool");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "dialects") dialects();
        else if (name == "rejected_dialects") rejected_dialects();
        else if (name.rfind("implicit_", 0) == 0) implicit_cxx(name);
        else if (name == "native_threads_link") native_threads_link();
        else if (name == "native_linux_links") native_linux_links();
        else if (name == "native_raw_zlib_link") native_raw_zlib_link();
        else if (name.rfind("native_math_", 0) == 0) native_math(name);
        else if (name == "flag_filtering") flag_filtering();
        else if (name == "preserved_flags") preserved_flags();
        else if (name == "definitions") definitions();
        else if (name == "rejected_definitions") rejected_definitions();
        else if (name == "library_source_filenames") library_source_filenames();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
