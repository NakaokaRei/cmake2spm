#include "native_zlib.hpp"
#include "files.hpp"

#include <iostream>
#include <fstream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

void private_edge(std::string_view which) {
    const Json edge{{"id","zlib"},{"backtrace",1}};
    Json consumer{
        {"type","STATIC_LIBRARY"},
        {"backtraceGraph",{{"commands",Json::array({"target_link_libraries"})},
            {"nodes",Json::array({Json{{"file",0}},
                                  Json{{"file",0},{"command",0},{"parent",0}}})}}},
        {"linkLibraries",Json::array({edge})},
        {"interfaceLinkLibraries",Json::array({edge})},
        {"compileDependencies",Json::array({edge})}
    };
    check(direct_private_native_zlib_edge(consumer, edge), "Direct PRIVATE link was rejected");
    if (which == "direct") return;
    if (which == "native_math" || which == "extra_fragment" || which == "duplicate_math" ||
        which == "reordered" || which == "forwarded_math") {
        const Json math{{"fragment", "m"}, {"backtrace",1}};
        consumer["linkLibraries"].push_back(math);
        consumer["interfaceLinkLibraries"].push_back(math);
        check(direct_private_native_zlib_edge(consumer, edge), "Direct native math and zlib rejected");
        if (which == "native_math") return;
        if (which == "extra_fragment") {
            consumer["linkLibraries"].push_back(Json{{"fragment","vendor"},{"backtrace",1}});
            consumer["interfaceLinkLibraries"] = consumer["linkLibraries"];
        } else if (which == "duplicate_math") {
            consumer["linkLibraries"].push_back(Json{{"fragment","-lm"},{"backtrace",1}});
            consumer["interfaceLinkLibraries"] = consumer["linkLibraries"];
        } else if (which == "reordered") {
            std::swap(consumer["interfaceLinkLibraries"][0], consumer["interfaceLinkLibraries"][1]);
        } else {
            consumer["linkLibraries"][1]["fromDependency"] = "wrapper";
            consumer["interfaceLinkLibraries"] = consumer["linkLibraries"];
        }
    }
    else if (which == "public") consumer["interfaceCompileDependencies"] = Json::array({edge});
    else if (which == "forwarded") consumer["linkLibraries"][0]["fromDependency"] = "wrapper";
    else if (which == "wrong_site") consumer["compileDependencies"][0]["backtrace"] = 2;
    else if (which == "duplicate") consumer["linkLibraries"].push_back(edge);
    else if (which == "compile_only") consumer["compileDependencies"].push_back(Json{{"id","other"},{"backtrace",1}});
    else if (which == "object_dependency") consumer["objectDependencies"] = Json::array({Json{{"id","other"}}});
    else throw std::runtime_error("Unknown test");
    check(!direct_private_native_zlib_edge(consumer, edge), "Unproven private link was accepted");
}

void linked_candidate(std::string_view which) {
    const Json imported{{"name", "ZLIB::ZLIB"}, {"type", "UNKNOWN_LIBRARY"}, {"imported", true},
                        {"backtrace", 0}, {"backtraceGraph", {
                            {"files", Json::array({"/toolchain/Modules/FindZLIB.cmake"})},
                            {"nodes", Json::array({Json{{"file", 0}}})}}}};
    Json targets{{"ZLIB::ZLIB::@import", imported}, {"consumer", {
        {"name", "consumer"}, {"type", "STATIC_LIBRARY"},
        {"linkLibraries", Json::array({Json{{"fragment", "/usr/lib/libz.so"}}})}}}};
    const Json edge{{"id", "ZLIB::ZLIB::@import"}};
    if (which == "unused_import") {
        check(!has_linked_native_zlib(targets), "Raw library path triggered an unused import probe");
        targets["consumer"].erase("linkLibraries");
        check(!has_linked_native_zlib(targets), "Unlinked import triggered a probe");
        return;
    }
    if (which == "linked_import") targets["consumer"]["linkLibraries"].push_back(edge);
    else if (which == "interface_import") targets["consumer"]["interfaceLinkLibraries"] = Json::array({edge});
    else if (which == "different_import") {
        targets["consumer"]["linkLibraries"].push_back(Json{{"id", "ZLIB::ZLIB::@other"}});
        check(!has_linked_native_zlib(targets), "Different import identity triggered probe");
        return;
    } else throw std::runtime_error("Unknown linked candidate case");
    check(has_linked_native_zlib(targets), "Actual named native zlib link did not trigger probe");
}

void inert_probe_metadata() {
    TempDirectory work;
    const auto build = fs::canonical(work.path);
    Strings defines;
    check(add_native_zlib_probe(build, defines), "Native probe was not installed");
    const auto path = build / "cmake2spm-native-zlib.cmake";
    check(inert_native_zlib_probe_metadata(build) == path, "Inert unmodified probe not recognized");
    fs::create_directory(build / "cmake2spm-native-zlib");
    check(!inert_native_zlib_probe_metadata(build), "Active probe metadata accepted");
    fs::remove(build / "cmake2spm-native-zlib");
    // Mutating bytes without changing length must also fail.
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.put('#');
    file.close();
    check(!inert_native_zlib_probe_metadata(build), "Modified probe accepted");
    fs::rename(path, build / "other.cmake");
    fs::create_symlink(build / "other.cmake", path);
    check(!inert_native_zlib_probe_metadata(build), "Symlink probe accepted");
}

void probe_preserves_hook() {
    TempDirectory build;
    Strings defines{"CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=custom.cmake"};
    check(!add_native_zlib_probe(fs::canonical(build.path), defines), "Existing configure hook replaced");
    check(defines.size() == 1 && defines.front().find("custom.cmake") != std::string::npos,
          "Existing configure hook changed");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected case");
        if (std::string_view(argv[1]) == "preserve_hook") probe_preserves_hook();
        else if (std::string_view(argv[1]) == "inert_probe_metadata") inert_probe_metadata();
        else if (std::string_view(argv[1]) == "unused_import" || std::string_view(argv[1]) == "linked_import" ||
                 std::string_view(argv[1]) == "interface_import" || std::string_view(argv[1]) == "different_import") linked_candidate(argv[1]);
        else private_edge(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
