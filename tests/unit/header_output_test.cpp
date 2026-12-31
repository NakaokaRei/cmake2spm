#include "header_output.hpp"
#include "files.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
std::string read(const fs::path &file) {
    std::ifstream stream(file);
    check(static_cast<bool>(stream), "Missing generated file");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

struct Fixture {
    TempDirectory temporary;
    const fs::path root = fs::canonical(temporary.path);
    const fs::path manifest = root / "Package.swift";
    const fs::path auxiliary = root / "SwiftPMHeaders", header_root = auxiliary / "Public";
    const fs::path facade_directory = root / "SwiftPMPrivateProducts";
    std::string modulemap = "module Public {}\n", umbrella = "_cmake2spm_umbrella.h", selected = "public";
    std::map<fs::path, fs::path> exports;
    std::map<std::string, Target> converted;
    TargetHeaderFiles public_headers;
    std::set<std::string> public_roots{"public"};
    NarrowLayoutPlan layout;
    std::map<std::string, std::string> facades;

    SourcePackageFiles files(bool auxiliary_needed, bool exports_headers = false) {
        return {root, manifest, auxiliary, header_root, facade_directory,
                auxiliary_needed, !auxiliary_needed, false, 0, true,
                false, exports_headers, false, modulemap, umbrella, selected, exports, converted,
                public_headers, public_roots, layout, facades};
    }
};

void narrow_output() {
    Fixture f;
    fs::create_directories(f.root / "public/src");
    fs::create_directories(f.root / "hidden/src");
    const auto header = f.root / "api.h";
    create_file(header, "int value(void);\n");

    Target owner;
    owner.name = "Public";
    owner.directory = "public";
    const auto public_parent = f.root / "public/SwiftPMHeaders";
    owner.headers = public_parent / "Public";
    f.converted.emplace("public", owner);
    f.public_headers["public"].emplace("api.h", header);
    f.layout.header_parents.emplace(public_parent, public_parent);

    Target facade;
    facade.name = "Hidden";
    facade.directory = "SwiftPMPrivateProducts/Hidden";
    facade.headers = f.root / facade.directory / "include";
    f.converted.emplace("facade", facade);
    f.public_roots.insert("facade");
    f.facades.emplace("hidden", "facade");
    f.public_headers["facade"].emplace("hidden/api.h", header);

    const auto hidden_parent = f.root / "hidden/SwiftPMHeaders";
    f.layout.header_parents.emplace(hidden_parent, hidden_parent);
    f.layout.module_maps.emplace(hidden_parent / "Hidden/module.modulemap", "Hidden_impl");

    const auto private_parent = f.root / "public/SwiftPMPrivateHeaders";
    f.layout.private_parents.insert(private_parent);
    f.layout.private_copies.emplace(private_parent / "Hidden/api.h", header);

    write_source_package_files(f.files(false), "manifest\n");
    check(read(f.manifest) == "manifest\n", "Manifest not published");
    check(read(owner.headers / "api.h") == read(header), "Public header copy mismatch");
    check(read(owner.headers / f.umbrella) == "#pragma once\n#include \"api.h\"\n", "Wrong umbrella");
    check(read(facade.headers / "hidden/api.h") == read(header), "Wrong facade header");
    check(read(f.root / facade.directory / "shim.c") == "typedef int cmake2spm_private_product_translation_unit;\n",
          "Missing facade shim");
    check(read(private_parent / "Hidden/api.h") == read(header), "Wrong scoped private header");
    check(read(hidden_parent / "Hidden/module.modulemap") == "module Hidden_impl {}\n", "Wrong private module");
}

void plain_installed_output() {
    Fixture f;
    const auto header = f.root / "api.h";
    create_file(header, "int value(void);\n");
    Target owner;
    owner.name = "Public";
    owner.headers = f.header_root;
    f.converted.emplace("public", owner);
    f.public_headers["public"].emplace("api.h", header);
    auto files = f.files(true);
    files.plain_installed_headers = true;
    write_source_package_files(files, "manifest\n");
    check(read(f.manifest) == "manifest\n", "Installed manifest not written");
    check(read(owner.headers / "api.h") == read(header), "Installed header copy mismatch");
    check(!fs::exists(owner.headers / "module.modulemap") && !fs::exists(owner.headers / f.umbrella),
          "Installed public headers should use SwiftPM's module map generation");
}
void explicit_umbrella_layout() {
    Fixture f;
    const auto main = f.root / "Public.h", nested = f.root / "detail.h";
    create_file(main, "#include \"Public/detail.h\"\n");
    create_file(nested, "int value(void);\n");
    f.exports.emplace("Public.h", main);
    f.exports.emplace("Public/detail.h", nested);
    write_source_package_files(f.files(true, true), "manifest\n");
    check(read(f.header_root / "module.modulemap") ==
          "module Public {\n  header \"Public.h\"\n  header \"Public/detail.h\"\n  export *\n}\n",
          "Ambiguous umbrella layout did not receive exact explicit module map");
    check(read(f.header_root / "Public.h") == read(main) &&
          read(f.header_root / "Public/detail.h") == read(nested), "Header bytes changed");
    Fixture flat;
    const auto header = flat.root / "Public.h";
    create_file(header, "int value(void);\n");
    flat.exports.emplace("Public.h", header);
    write_source_package_files(flat.files(true, true), "manifest\n");
    check(!fs::exists(flat.header_root / "module.modulemap"), "Unambiguous umbrella should use SwiftPM default");

    for (const auto plain_installed : {false, true}) {
        Fixture mixed;
        const auto source = mixed.root / "api.hpp";
        create_file(source, "int value();\n");
        Target owner;
        owner.name = "Public";
        owner.cxx = true;
        owner.headers = mixed.header_root;
        mixed.converted.emplace("public", owner);
        auto &headers = plain_installed ? mixed.public_headers["public"] : mixed.exports;
        headers.emplace("public.h", source);
        headers.emplace("nested/api.hpp", source);
        auto files = mixed.files(true, !plain_installed);
        files.plain_installed_headers = plain_installed;
        write_source_package_files(files, "manifest\n");
        check(read(owner.headers / "module.modulemap") ==
              "module Public {\n  header \"public.h\"\n  header \"nested/api.hpp\"\n  export *\n}\n",
              "Case-insensitive umbrella layout should name exact C++ headers");
        check(read(owner.headers / "nested/api.hpp") == read(source), "Nested C++ header changed");
    }
}

void incomplete_flat_umbrella_output() {
    for (const bool plain_installed : {false, true}) {
        for (const bool uncovered : {false, true}) {
            Fixture f;
            const auto header = f.root / "Public.h";
            create_file(header, "#pragma once\n#include \"included.h\"\n// #include \"config.h\"\n");
            create_file(f.root / "included.h", "int value(void);\n");
            create_file(f.root / "config.h", "#define CONFIG_VALUE 42\n");
            Target owner;
            owner.name = "Public";
            owner.headers = f.header_root;
            f.converted.emplace("public", owner);
            auto &headers = plain_installed ? f.public_headers["public"] : f.exports;
            headers.emplace("Public.h", header);
            headers.emplace("included.h", f.root / "included.h");
            if (uncovered) headers.emplace("config.h", f.root / "config.h");
            auto files = f.files(true, !plain_installed);
            files.plain_installed_headers = plain_installed;
            write_source_package_files(files, "manifest\n");
            const auto map = owner.headers / "module.modulemap";
            if (uncovered)
                check(read(map) == "module Public {\n  header \"Public.h\"\n  header \"config.h\"\n  header \"included.h\"\n  export *\n}\n",
                      "Incomplete flat C umbrella did not emit exact header list");
            else
                check(!exists_any(map), "Complete literal C umbrella was unnecessarily replaced");
        }
        for (const bool cxx : {false, true}) {
            Fixture f;
            const auto header = f.root / "Public.h";
            create_file(header, cxx ? "int value();\n" : "#include UNRESOLVED_HEADER\n");
            create_file(f.root / "config.h", "#define CONFIG_VALUE 42\n");
            Target owner;
            owner.name = "Public";
            owner.cxx = cxx;
            owner.headers = f.header_root;
            f.converted.emplace("public", owner);
            auto &headers = plain_installed ? f.public_headers["public"] : f.exports;
            headers.emplace("Public.h", header);
            headers.emplace("config.h", f.root / "config.h");
            auto files = f.files(true, !plain_installed);
            files.plain_installed_headers = plain_installed;
            write_source_package_files(files, "manifest\n");
            check(!exists_any(owner.headers / "module.modulemap"),
                  "Unproven C or C++ flat umbrella was changed");
        }
    }
}
void public_header_prelude_output() {
    Fixture f;
    const auto header = f.root / "api.h";
    create_file(header, "size_t value(FILE *file);\n");
    Target owner; owner.name = "Public"; owner.headers = f.header_root;
    f.converted.emplace("public", owner);
    f.exports.emplace("api.h", header);
    auto files = f.files(true,true);
    files.public_header_preludes = {"stddef.h", "stdio.h"};
    write_source_package_files(files,"manifest\n");
    check(read(owner.headers / "_cmake2spm_public.h") ==
          "#pragma once\n#include <stddef.h>\n#include <stdio.h>\n#include \"api.h\"\n",
          "Prelude order or exact public header set changed");
    check(read(owner.headers / "module.modulemap") ==
          "module Public {\n  umbrella header \"_cmake2spm_public.h\"\n  export *\n}\n",
          "Prelude umbrella not used by the module");
    check(read(owner.headers / "api.h") == read(header), "Original header bytes changed");
    const auto reject = [](auto call) {
        bool rejected = false;
        try { call(); } catch (const std::runtime_error &) { rejected = true; }
        check(rejected, "Unproven prelude accepted");
    };
    reject([] { validate_public_header_preludes({"../stdio.h"}); });
    reject([] { validate_public_header_preludes({"stdio.h","stdio.h"}); });
    reject([] { validate_prelude_exports({{"_CMAKE2SPM_PUBLIC.H","unused"}}); });
    reject([] { validate_prelude_exports({{"api.hpp","unused"}}); });
}

void explicit_header_map_output() {
    Fixture f;
    Target owner; owner.name = "Public"; owner.headers = f.root / "include";
    fs::create_directories(owner.headers / "api");
    create_file(owner.headers / "api/main.h", "#include \"helper.h\"\n");
    create_file(owner.headers / "api/helper.h", "int value(void);\n");
    create_file(owner.headers / "other.h", "#error unsupported destination\n");
    const auto map = explicit_module_header_map(f.root, owner, "api/main.h");
    check(map == "module Public {\n  header \"api/main.h\"\n  export *\n}\n",
          "Explicit entry header map changed");
    check(!exists_any(owner.headers / "module.modulemap"), "Validation unexpectedly wrote files");
    const auto reject = [&](const std::string &name) {
        bool rejected = false;
        try { explicit_module_header_map(f.root, owner, name); }
        catch (const std::exception &) { rejected = true; }
        check(rejected, "Invalid explicit entry header accepted");
    };
    for (const auto *name : {"../api.h", "api/../other.h", "api/./main.h",
                            "/api/main.h", "api/MAIN.h", "api/missing.h", "api/main.hpp"})
        reject(name);
    fs::create_symlink(owner.headers / "api/main.h", owner.headers / "alias.h");
    reject("alias.h");
    owner.cxx = true; reject("api/main.h"); owner.cxx = false;
    create_file(owner.headers / "Module.modulemap", "module Existing {}\n");
    reject("api/main.h");
    check(read(owner.headers / "Module.modulemap") == "module Existing {}\n", "Existing map changed");
}

void auxiliary_rollback() {
    Fixture f;
    f.exports.emplace("missing.h", f.root / "absent.h");
    try {
        write_source_package_files(f.files(true, true), "manifest\n");
    } catch (const std::exception &) {
        check(!fs::exists(f.auxiliary), "Failed auxiliary write was not rolled back");
        check(!fs::exists(f.manifest), "Published a manifest before writing headers");
        return;
    }
    throw std::runtime_error("Missing input did not fail");
}

void existing_auxiliary() {
    Fixture f;
    fs::create_directory(f.auxiliary);
    create_file(f.auxiliary / "keep", "unchanged");
    try {
        write_source_package_files(f.files(true), "manifest\n");
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find("refusing to overwrite") != std::string_view::npos,
              "Wrong rejection");
        check(read(f.auxiliary / "keep") == "unchanged", "Existing auxiliary files changed");
        check(!fs::exists(f.manifest), "Published a manifest despite pre-existing auxiliary directory");
        return;
    }
    throw std::runtime_error("Existing auxiliary directory was accepted");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "narrow_output") narrow_output();
        else if (name == "auxiliary_rollback") auxiliary_rollback();
        else if (name == "existing_auxiliary") existing_auxiliary();
        else if (name == "plain_installed_output") plain_installed_output();
        else if (name == "explicit_umbrella_layout") explicit_umbrella_layout();
        else if (name == "incomplete_flat_umbrella_output") incomplete_flat_umbrella_output();
        else if (name == "explicit_header_map_output") explicit_header_map_output();
        else if (name == "public_header_prelude_output") public_header_prelude_output();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
