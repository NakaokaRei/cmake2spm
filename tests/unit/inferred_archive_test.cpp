#include "inferred_archive.hpp"
#include "conversion.hpp"
#include "files.hpp"

#include <iostream>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;
using Json = nlohmann::json;

namespace {
void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

struct Fixture {
    TempDirectory temporary;
    fs::path root = fs::canonical(temporary.path);
    Json consumer{{"type","STATIC_LIBRARY"},
        {"backtraceGraph",{{"commands",Json::array({"target_link_libraries"})},
            {"nodes",Json::array({Json{{"file",0}},Json{{"command",0},{"file",0},{"parent",0}}})}}},
        {"linkLibraries",Json::array()}, {"interfaceLinkLibraries",Json::array()},
        {"compileDependencies",Json::array()},
        {"compileGroups",Json::array({Json{{"language","C"},{"includes",Json::array()}}})}};
    std::vector<Json> imports;

    void add(const std::string &name) {
        const auto relative = fs::path("vendor") / name / "headers";
        const auto headers = root / relative;
        const auto header = name + ".h";
        const auto archive = root / "vendor" / name / ("lib" + name + ".a");
        fs::create_directories(headers);
        create_file(headers / header, "int value(void);\n");
        create_file(headers / "module.modulemap", "module " + name + " { header \"" + header + "\" export * }\n");
        create_file(archive, "!<arch>\n"); // Metadata only, never packaged or linked.
        Json link{{"id",name},{"backtrace",1}};
        for (const auto *key : {"linkLibraries","interfaceLinkLibraries","compileDependencies"})
            consumer[key].push_back(link);
        consumer["compileGroups"][0]["includes"].push_back(Json{{"path",headers.string()},{"backtrace",1}});
        imports.push_back(Json{{"id",name},{"name",name},{"type","STATIC_LIBRARY"},{"abstract",true},{"imported",true},
            {"fileSets",Json::array({Json{{"type","HEADERS"},{"visibility","INTERFACE"},
                                 {"baseDirectories",Json::array({relative.generic_string()})}}})},
            {"interfaceIncludes",Json::array({Json{{"path",headers.string()}}})},
            {"interfaceSources",Json::array({Json{{"path",(relative/header).generic_string()},
                {"fileSetIndex",0},{"fileSetIndexes",Json::array({0})}}})},
            {"artifacts",Json::array({Json{{"path",archive.string()}}})}});
    }
    InferredArchives infer() const { return infer_private_archives(root, consumer, imports, "Wrapper"); }
};
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected case");
        Fixture f;
        f.add("First");
        f.add("Second");
        f.add("Third");
        check(f.infer().size() == 3, "Expected each imported archive to be inferred");
        const std::string_view which = argv[1];
        if (which == "three") return 0;
        if (which == "bare_apple_options" || which == "bare_apple_defines" || which == "bare_apple_targets" ||
            which == "bare_apple_mapping" || which == "bare_apple_preview") {
            Options o;
            o.multiple_products = o.auto_headers = true;
            o.stage_dir = f.root / "stage";
            if (which == "bare_apple_defines") o.defines.push_back("CMAKE_BUILD_TYPE=Release");
            if (which == "bare_apple_targets") o.product_targets.push_back("One");
            if (which == "bare_apple_mapping") o.package_map = f.root / "map.json";
            if (which == "bare_apple_preview") { o.print_manifest = true; o.stage_dir.clear(); }
            check(bare_staged_apple_archive_options(o) == (which == "bare_apple_options"),
                  "Default Apple archive mode must not reinterpret an explicit conversion choice");
            return 0;
        }

        if (which == "mixed_headers" || which == "mixed_module" || which == "mixed_shadow" ||
            which == "mixed_symlink" || which == "mixed_overlap") {
            const auto path = f.root / "existing/Headers";
            fs::create_directories(path);
            create_file(path / "Another.h", "int another(void);");
            create_file(path / "module.modulemap", "module Existing { header \"Another.h\" export * }");
            auto archives = f.infer();
            std::map<std::string, fs::path> existing{{"Existing", path}};
            if (which == "mixed_module") existing = {{"first", path}};
            if (which == "mixed_shadow") create_file(path / "fIrSt.H", "int other;");
            if (which == "mixed_symlink") fs::create_symlink(path / "Another.h", path / "Alias.h");
            if (which == "mixed_overlap") existing = {{"Existing", archives.at("First").headers_root}};
            if (which == "mixed_headers") {
                validate_mixed_archive_headers(archives, existing, "Wrapper");
                return 0;
            }
            try { validate_mixed_archive_headers(archives, existing, "Wrapper"); }
            catch (const std::runtime_error &) { return 0; }
            throw std::runtime_error("Unproven mixed static XCFramework headers accepted");
        }

        if (which == "multiple_owners" || which == "conflicting_owner" ||
            which == "duplicate_owner" || which == "cross_product_collision") {
            InferredArchives combined;
            auto first = f.infer();
            merge_inferred_archive_owner(combined, first, "RootA");
            auto second = first;
            if (which == "conflicting_owner")
                second.at("First").archive = second.at("Second").archive;
            if (which == "multiple_owners") {
                merge_inferred_archive_owner(combined, second, "RootB");
                validate_inferred_archive_set(combined, {"RootA", "RootB"});
                check(combined.size() == 3 && combined.at("First").owners ==
                      std::set<std::string>{"RootA", "RootB"}, "Expected deduplicated archive with proven owners");
                return 0;
            }
            try {
                if (which == "cross_product_collision")
                    validate_inferred_archive_set(combined, {"RootA", "first"});
                else
                    merge_inferred_archive_owner(combined, second, which == "duplicate_owner" ? "RootA" : "RootB");
            } catch (const std::runtime_error &) { return 0; }
            throw std::runtime_error("Unproven shared archive owner accepted");
        }

        if (which == "unknown_proof" || which == "unknown_configured_proof" ||
            which == "unknown_missing" || which == "unknown_extra_line" ||
            which == "unknown_nonroot" || which == "unknown_wrong_extension" ||
            which == "unknown_config_path" || which == "unknown_mismatch" ||
            which == "unknown_unsupported" || which == "unknown_duplicate_target" ||
            which == "unknown_incomplete_config" || which == "unknown_implicit_mapping" ||
            which == "unknown_cache_mapping") {
            auto candidate = f.imports[0];
            const auto path = candidate.at("artifacts")[0].at("path").get<std::string>();
            candidate.erase("artifacts");
            candidate["type"] = "UNKNOWN_LIBRARY";
            candidate["paths"] = Json{{"source","."},{"build","."}};
            const auto build = f.root / "build";
            fs::create_directory(build);
            create_file(build / "CMakeCache.txt", which == "unknown_cache_mapping" ?
                "CMAKE_MAP_IMPORTED_CONFIG_RELEASE:UNINITIALIZED=DEBUG\n" : "// ordinary configure\n");
            const auto evidence = build / "cmake2spm-unknown-archives.jsonl";
            std::string trace = Json{{"version",{{"major",1},{"minor",2}}}}.dump() + "\n";
            const auto event = [&](const std::string &command, const std::vector<std::string> &args) {
                trace += Json{{"cmd", command},{"args",args}}.dump() + "\n";
            };
            if (which == "unknown_implicit_mapping")
                event("set", {"CMAKE_MAP_IMPORTED_CONFIG_RELEASE","DEBUG"});
            event("add_library", {"First","UNKNOWN","IMPORTED"});
            if (which == "unknown_duplicate_target") event("add_library", {"First","UNKNOWN","IMPORTED"});
            if (which == "unknown_configured_proof" || which == "unknown_incomplete_config") {
                event("set_target_properties", {"First","PROPERTIES","IMPORTED_CONFIGURATIONS","DEBUG;RELEASE",
                    "IMPORTED_LOCATION_RELEASE",path,"SYSTEM","FALSE"});
                if (which == "unknown_configured_proof")
                    event("set_property", {"TARGET","First","PROPERTY","IMPORTED_LOCATION_DEBUG",path});
            } else {
                const auto shared = f.root / "vendor/First/libFirst.so";
                const auto other = f.root / "vendor/First/libOther.a";
                create_file(shared, "not an archive");
                create_file(other, "!<arch>\n");
                event("set_target_properties", {"First","PROPERTIES","IMPORTED_LOCATION",
                    which == "unknown_wrong_extension" ? shared.string() : path,"SYSTEM","FALSE"});
                if (which == "unknown_mismatch")
                    event("set_property", {"TARGET","First","PROPERTY","IMPORTED_LOCATION_DEBUG",other.string()});
                if (which == "unknown_unsupported")
                    event("set_property", {"TARGET","First","PROPERTY","MAP_IMPORTED_CONFIG_RELEASE","DEBUG"});
            }
            if (which == "unknown_extra_line") trace += "not json\n";
            if (which != "unknown_missing") create_file(evidence, trace);
            if (which == "unknown_nonroot") candidate["paths"]["source"] = "subdir";
            if (which == "unknown_proof" || which == "unknown_configured_proof") {
                const auto resolved = resolve_unknown_archive(candidate, build, "Release");
                check(resolved.at("id") == candidate.at("id") &&
                      resolved.at("artifacts")[0].at("path") == path,
                      "Expected exact evaluated archive path and imported target identity");
                f.imports[0] = resolved;
                check(f.infer().at("First").archive == path, "Expected existing static archive validation");
                return 0;
            }
            try {
                (void)resolve_unknown_archive(candidate, build,
                    which == "unknown_config_path" ? ".." : "Release");
            } catch (const std::runtime_error &) { return 0; }
            throw std::runtime_error("Unproven UNKNOWN IMPORTED archive accepted");
        }

        if (which == "include_directory" || which == "directory_extra" || which == "directory_symlink" ||
            which == "directory_sources" || which == "directory_cxx" || which == "directory_multiple") {
            f.imports[0].erase("fileSets");
            f.imports[0].erase("interfaceSources");
            const auto headers = f.root / "vendor/First/headers";
            const auto map = headers / "module.modulemap";
            fs::remove(map);
            if (which == "include_directory") {
                fs::create_directory(headers / "detail");
                create_file(headers / "detail/Types.h", "typedef int value_t;\n");
                const auto inferred = f.infer().at("First");
                check(inferred.directory_headers && inferred.exported_headers ==
                      std::set<fs::path>{"First.h","detail/Types.h"}, "Expected complete public C include tree");
                check(inferred.generated_modulemap ==
                      "module First {\n  header \"First.h\"\n  header \"detail/Types.h\"\n  export *\n}\n",
                      "Expected a map containing the exact inferred headers");
                return 0;
            }
            if (which == "directory_extra") create_file(headers / "readme.txt", "unexpected");
            else if (which == "directory_symlink") fs::create_symlink(headers / "First.h", headers / "Alias.h");
            else if (which == "directory_sources") f.imports[0]["interfaceSources"] = Json::array({Json{{"path","other.h"}}});
            else if (which == "directory_cxx") f.consumer["compileGroups"][0]["language"] = "CXX";
            else if (which == "directory_multiple")
                f.imports[0]["interfaceIncludes"].push_back(Json{{"path",(f.root/"vendor/Second/headers").string()}});
        }
        if (which == "cxx_directory_map" || which == "cxx_directory_extra" ||
            which == "cxx_directory_symlink" || which == "cxx_directory_mixed" ||
            which == "cxx_directory_no_apple" || which == "cxx_directory_h_only") {
            f.imports[0].erase("fileSets");
            f.imports[0].erase("interfaceSources");
            const auto headers = f.root / "vendor/First/headers";
            fs::remove(headers / "module.modulemap");
            f.consumer["compileGroups"][0]["language"] = "CXX";
            if (which != "cxx_directory_h_only") {
                fs::create_directory(headers / "nested");
                create_file(headers / "nested/Types.hpp", "struct Value { int x; };\n");
            }
            if (which == "cxx_directory_map") {
                auto result = infer_private_archives(f.root, f.consumer, f.imports, "Wrapper", true);
                auto &first = result.at("First");
                check(first.directory_headers && first.exported_headers ==
                      std::set<fs::path>{"First.h", "nested/Types.hpp"} &&
                      first.generated_modulemap == "module First {\n  requires cplusplus\n  header \"First.h\"\n  header \"nested/Types.hpp\"\n  export *\n}\n",
                      "Expected complete inferred C++ header tree");
                check(!fs::exists(headers / "module.modulemap"), "Source directory must remain unchanged");
                return 0;
            }
            if (which == "cxx_directory_extra") create_file(headers / "nested/implementation.cpp", "int i;\n");
            if (which == "cxx_directory_symlink") fs::create_symlink(headers / "First.h", headers / "Alias.h");
            if (which == "cxx_directory_mixed") {
                auto c_group = f.consumer["compileGroups"][0];
                c_group["language"] = "C";
                f.consumer["compileGroups"].push_back(c_group);
            }
            try {
                (void)infer_private_archives(f.root, f.consumer, f.imports, "Wrapper", which != "cxx_directory_no_apple");
            } catch (const std::runtime_error &) { return 0; }
            throw std::runtime_error("Unproven C++ include tree accepted");
        }

        if (which == "generate_cxx_map" || which == "cxx_map_mixed" ||
            which == "cxx_map_no_apple" || which == "cxx_map_h_only") {
            const auto headers = f.root / "vendor/First/headers";
            fs::remove(headers / "module.modulemap");
            f.consumer["compileGroups"][0]["language"] = "CXX";
            if (which != "cxx_map_h_only") {
                create_file(headers / "Types.hpp", "struct Value { int x; };\n");
                f.imports[0]["interfaceSources"].push_back(Json{{"path","vendor/First/headers/Types.hpp"},
                    {"fileSetIndex",0},{"fileSetIndexes",Json::array({0})}});
            }
            if (which == "cxx_map_mixed") {
                auto c_group = f.consumer["compileGroups"][0];
                c_group["language"] = "C";
                f.consumer["compileGroups"].push_back(c_group);
            }
            if (which == "generate_cxx_map") {
                const auto result = infer_private_archives(f.root, f.consumer, f.imports, "Wrapper", true);
                check(result.at("First").generated_modulemap ==
                      "module First {\n  requires cplusplus\n  header \"First.h\"\n  header \"Types.hpp\"\n  export *\n}\n",
                      "Expected exact C++ module map");
                check(result.at("Second").generated_modulemap.empty() && !fs::exists(headers / "module.modulemap"),
                      "Existing module maps are preserved and source trees remain unchanged");
                return 0;
            }
            try {
                (void)infer_private_archives(f.root, f.consumer, f.imports, "Wrapper", which != "cxx_map_no_apple");
            } catch (const std::runtime_error &) { return 0; }
            throw std::runtime_error("Unproven automatic C++ module map accepted");
        }

        if (which == "generate_map" || which == "ambiguous_map_name" || which == "cxx_map" ||
            which == "symlink_map" || which == "nested_map") {
            const auto map = f.root / "vendor/First/headers/module.modulemap";
            fs::remove(map);
            if (which == "generate_map") {
                const auto result = f.infer();
                check(result.at("First").generated_modulemap == "module First {\n  header \"First.h\"\n  export *\n}\n",
                      "Expected canonical generated module map");
                check(!fs::exists(map), "Module map must not be written to the CMake source");
                check(result.at("Second").generated_modulemap.empty(), "Existing module map must be preserved");
                return 0;
            }
            if (which == "ambiguous_map_name") {
                const auto archive = f.root / "vendor/First/libOther.a";
                create_file(archive, "!<arch>\n");
                f.imports[0]["artifacts"][0]["path"] = archive.string();
            } else if (which == "cxx_map") f.consumer["compileGroups"][0]["language"] = "CXX";
            else if (which == "nested_map") {
                fs::create_directory(map.parent_path() / "nested");
                create_file(map.parent_path() / "nested/module.modulemap", "module Other {}\n");
            } else fs::create_symlink("nonexistent.modulemap", map);
        }
        const char *expected = nullptr;
        if (which == "directory_extra") expected = "must contain only C .h headers";
        else if (which == "directory_symlink") expected = "unsafe or ambiguous entry";
        else if (which == "directory_sources") expected = "may not have other interface sources";
        else if (which == "directory_cxx") expected = "ordinary C consumer";
        else if (which == "directory_multiple") expected = "one ordinary include directory";
        else if (which == "ambiguous_map_name") expected = "matching imported target and archive names";
        else if (which == "cxx_map") expected = "ordinary C consumer";
        else if (which == "symlink_map") expected = "root module.modulemap is required";
        else if (which == "nested_map") expected = "cannot replace another declared module map";
        else if (which == "archive_collision") {
            f.imports[1]["artifacts"] = f.imports[0]["artifacts"];
            expected = "duplicate inferred archive path";
        } else if (which == "module_collision") {
            const auto map = f.root / "vendor/Second/headers/module.modulemap";
            fs::remove(map);
            create_file(map, "module first { header \"Second.h\" export * }\n");
            expected = "duplicate or colliding inferred binary module";
        } else if (which == "header_shadow") {
            create_file(f.root / "vendor/Second/headers/first.h", "#error shadowed header\n");
            expected = "colliding inferred archive public header names";
        } else if (which == "public_link") {
            f.consumer["interfaceCompileDependencies"] = Json::array({Json{{"id","Second"},{"backtrace",1}}});
            expected = "public header dependency needs explicit mapping";
        } else throw std::runtime_error("Unknown test");
        try { (void)f.infer(); }
        catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            return 0;
        }
        throw std::runtime_error("Unproven inferred archive accepted");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
