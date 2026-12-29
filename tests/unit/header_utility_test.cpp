#include "header_utility.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;
namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Action> void rejects(Action action, std::string_view expected) {
    try { action(); }
    catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

struct Fixture {
    TempDirectory temporary;
    fs::path base = fs::canonical(temporary.path), source = base / "source", build = base / "build";
    Options options;
    Fixture() {
        fs::create_directories(source);
        fs::create_directories(build);
        options.target = "SDK";
        options.module_name = "SDK";
        options.build_headers = {"generate=generated/version.h"};
        create_file(source / "sdk.c", "int answer(void) { return 42; }\n");
        create_file(source / "helper.c", "int helper(void) { return 1; }\n");
    }
    void setup(bool direct = true, bool compiled = false, bool mutates = false, bool two = false, bool declared = false, bool overlap = false, bool generated_c = false) {
        create_file(source / "generate.cmake", "file(WRITE \"${HEADER}\" \"#define VALUE 42\\n\")\n" +
            std::string(mutates ? "file(WRITE \"${SOURCE_DIR}/unexpected\" \"changed\")\n" : ""));
        std::string cmake = R"cmake(cmake_minimum_required(VERSION 4.5)
project(HeaderUtility LANGUAGES C)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND "${CMAKE_COMMAND}" "-DHEADER=${CMAKE_CURRENT_BINARY_DIR}/generated/version.h"
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake")
add_custom_target(generate DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")
add_library(SDK STATIC sdk.c)
)cmake";
        if (direct) cmake += "add_dependencies(SDK generate)\n";
        if (compiled) cmake += "add_library(Helper STATIC helper.c)\nadd_dependencies(generate Helper)\n";
        if (two) cmake += R"cmake(add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/other.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND "${CMAKE_COMMAND}" "-DHEADER=${CMAKE_CURRENT_BINARY_DIR}/generated/other.h"
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake")
add_custom_target(other DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/other.h")
add_dependencies(SDK other)
)cmake";
        if (declared) {
            cmake += "target_sources(SDK PRIVATE \"${CMAKE_CURRENT_BINARY_DIR}/generated/version.h\")\n";
            if (two) cmake += "target_sources(SDK PRIVATE \"${CMAKE_CURRENT_BINARY_DIR}/generated/other.h\")\n";
        }
        if (overlap) cmake += "add_custom_target(alias DEPENDS generate)\nadd_dependencies(SDK alias)\n";
        if (generated_c) cmake += R"cmake(add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/source.c"
    COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/generated/source.c")
target_sources(SDK PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/source.c")
)cmake";
        create_file(source / "CMakeLists.txt", cmake);
        configure(source, build, {}, true);
    }
    MaterializedHeaderUtilities run() const {
        return materialize_header_utilities(options, source, source, build);
    }
};

void verified_utility() {
    Fixture f; f.setup();
    const auto result = f.run();
    check(!result.owner.empty() && result.ids.size() == 1, "Expected one evaluated utility");
    check(result.rules.count(f.build / "generated/version.h.rule") == 1, "Missing exact generated rule");
    check(fs::is_regular_file(f.build / "generated/version.h"), "Expected generated file");
    check(!exists_any(f.source / "generated/version.h"), "Original source tree changed");
}
void rejected_utility() {
    Fixture unstaged;
    unstaged.options.project = unstaged.source;
    rejects([&] { generate(unstaged.options); }, "disposable conversion source tree");
    check(!exists_any(unstaged.source / "generated/version.h"), "Unstaged project was modified");
    Fixture missing; missing.setup(false);
    rejects([&] { missing.run(); }, "direct add_dependencies target");
    check(!exists_any(missing.build / "generated/version.h"), "Unproven utility executed");
    Fixture compiled; compiled.setup(true, true);
    rejects([&] { compiled.run(); }, "non-compiling utility targets");
    check(!exists_any(compiled.build / "generated/version.h"), "Compiled graph executed");
    Fixture wrong; wrong.setup(); wrong.options.build_headers = {"generate=generated/incorrect.h"};
    rejects([&] { wrong.run(); }, "no evaluated generated rule");
    check(!exists_any(wrong.build / "generated/version.h"), "Incorrect output executed");
    Fixture swapped; swapped.setup(true, false, false, true);
    swapped.options.build_headers = {"other=generated/version.h", "generate=generated/other.h"};
    rejects([&] { swapped.run(); }, "no evaluated generated rule");
    check(!exists_any(swapped.build / "generated/version.h") && !exists_any(swapped.build / "generated/other.h"),
          "Utility executed for another utility's output");
}
void verified_inferred_headers() {
    Fixture f;
    f.setup(true, false, false, true, true);
    f.options.build_headers.clear();
    f.options.build_header_utilities = {"generate", "other"};
    const auto result = f.run();
    check(result.inferred_headers == Strings{"generated/version.h", "generated/other.h"}, "Lost inferred output paths");
    check(result.inferred_prebuilt == Strings{"generate=generated/version.h", "other=generated/other.h"}, "Lost utility ownership");
    check(fs::is_regular_file(f.build / "generated/version.h") && fs::is_regular_file(f.build / "generated/other.h"), "Expected both generated headers");
    check(!exists_any(f.source / "generated/version.h"), "Source input unexpectedly changed");
}

void rejected_inferred_headers() {
    Fixture missing; missing.setup(true, false, false, true, true);
    missing.options.build_headers.clear(); missing.options.build_header_utilities = {"generate"};
    rejects([&] { missing.run(); }, "no selected utility rule");
    check(!exists_any(missing.build / "generated/version.h"), "Missing utility proof executed a build");
    Fixture ambiguous; ambiguous.setup(true, false, false, false, true, true);
    ambiguous.options.build_headers.clear(); ambiguous.options.build_header_utilities = {"alias", "generate"};
    rejects([&] { ambiguous.run(); }, "Ambiguous header utility ownership");
    check(!exists_any(ambiguous.build / "generated/version.h"), "Ambiguous utility proof executed a build");
    Fixture undeclared; undeclared.setup();
    undeclared.options.build_headers.clear(); undeclared.options.build_header_utilities = {"generate"};
    rejects([&] { undeclared.run(); }, "No evaluated build-generated header inputs");
    check(!exists_any(undeclared.build / "generated/version.h"), "Undeclared output executed a build");
    Fixture compiled; compiled.setup(true, false, false, false, true, false, true);
    compiled.options.build_headers.clear(); compiled.options.build_header_utilities = {"generate"};
    rejects([&] { compiled.run(); }, "only ordinary generated headers");
    check(!exists_any(compiled.build / "generated/version.h"), "Generated C source executed a build");
}

void rejects_source_mutation() {
    Fixture changed; changed.setup(true, false, true);
    rejects([&] { changed.run(); }, "changed source files or CMake File API metadata");
    check(exists_any(changed.source / "unexpected"), "Fixture did not exercise source mutation");
}
} // namespace
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "verified_utility") verified_utility();
        else if (name == "rejected_utility") rejected_utility();
        else if (name == "rejects_source_mutation") rejects_source_mutation();
        else if (name == "verified_inferred_headers") verified_inferred_headers();
        else if (name == "rejected_inferred_headers") rejected_inferred_headers();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
