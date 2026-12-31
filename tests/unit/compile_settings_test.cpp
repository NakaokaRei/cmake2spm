#include "compiler_metadata.hpp"
#include "compile_settings.hpp"
#include "native_linux_libraries.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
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
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "dialects") dialects();
        else if (name == "rejected_dialects") rejected_dialects();
        else if (name.rfind("implicit_", 0) == 0) implicit_cxx(name);
        else if (name == "native_linux_links") native_linux_links();
        else if (name.rfind("native_math_", 0) == 0) native_math(name);
        else if (name == "flag_filtering") flag_filtering();
        else if (name == "preserved_flags") preserved_flags();
        else if (name == "definitions") definitions();
        else if (name == "rejected_definitions") rejected_definitions();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
