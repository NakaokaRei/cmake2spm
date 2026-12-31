#include "header_output.hpp"
#include "header_dependency_closure.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <regex>

namespace cmake2spm {
namespace {

// SwiftPM cannot infer an umbrella layout when <module>.h and a directory
// are siblings. A flat C umbrella can also miss a separately installed
// sibling header. Enumerate exactly the proven public headers rather
// than broadening the module to unspecified directory contents.
void write_ambiguous_umbrella_map(const fs::path &directory, const std::string &module,
                                  const std::map<fs::path, fs::path> &headers, bool flat_c) {
    const bool nested = std::any_of(headers.begin(), headers.end(), [](const auto &entry) {
        return !entry.first.parent_path().empty();
    });
    if (!nested && (!flat_c || headers.size() < 2)) return;
    const auto folded = [](std::string name) {
        std::transform(name.begin(), name.end(), name.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    };
    // A case-insensitive filesystem can resolve Public.h to public.h.
    // Match that ambiguity portably while naming the actual exported file.
    const auto candidate = folded(module + ".h");
    std::string umbrella;
    for (const auto &[relative, source] : headers) {
        if (!relative.parent_path().empty() || folded(relative.generic_string()) != candidate) continue;
        if (!umbrella.empty()) fail("Ambiguous case-insensitive exported umbrella header.");
        umbrella = relative.generic_string();
    }
    if (umbrella.empty()) return;
    if (!nested) {
        const auto closure = flat_c_header_closure(directory, {directory / umbrella});
        if (!closure || std::all_of(headers.begin(), headers.end(), [&](const auto &entry) {
                return closure->count(directory / entry.first) != 0;
            })) return;
    }
    Strings remaining;
    for (const auto &[relative, source] : headers)
        if (relative != umbrella) remaining.push_back(relative.generic_string());
    std::sort(remaining.begin(), remaining.end());
    std::string map = "module " + module + " {\n  header " + swift(umbrella) + "\n";
    for (const auto &relative : remaining)
        map += "  header " + swift(relative) + "\n";
    create_file(directory / "module.modulemap", map + "  export *\n}\n");
}

constexpr const char *prelude_umbrella = "_cmake2spm_public.h";

void write_prelude_modulemap(const Target &target, const fs::path &root,
    const std::map<fs::path, fs::path> &headers, const Strings &preludes) {
    validate_public_header_preludes(preludes);
    validate_prelude_exports(headers);
    std::string umbrella = "#pragma once\n";
    for (const auto &prelude : preludes) umbrella += "#include <" + prelude + ">\n";
    for (const auto &[relative, source] : headers)
        umbrella += "#include " + swift(relative.generic_string()) + "\n";
    create_file(root / prelude_umbrella, umbrella);
    create_file(root / "module.modulemap", "module " + target.name +
        " {\n  umbrella header " + swift(prelude_umbrella) + "\n  export *\n}\n");
}

} // namespace

void validate_public_header_preludes(const Strings &preludes) {
    static const std::set<std::string> allowed{"stddef.h", "stdint.h", "stdbool.h", "stdio.h",
                                             "stdlib.h", "string.h", "limits.h"};
    std::set<std::string> unique;
    for (const auto &header : preludes)
        if (!allowed.count(header) || !unique.insert(header).second)
            fail("Unsupported or duplicate C standard header prelude: " + header);
}

void validate_prelude_exports(const std::map<fs::path, fs::path> &headers) {
    if (headers.empty()) fail("--public-header-prelude requires exact exported C headers.");
    for (const auto &[path, source] : headers) {
        auto name = path.generic_string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == prelude_umbrella || name.rfind(std::string(prelude_umbrella) + "/", 0) == 0 ||
            path.extension() != ".h")
            fail("Public header prelude requires unambiguous C header exports: " + path.generic_string());
    }
}

std::string explicit_module_header_map(const fs::path &root, const Target &target,
                                       const std::string &entry) {
    const auto &directory = target.headers;
    const fs::path relative(entry);
    if (target.cxx || target.dynamic || target.executable ||
        !std::regex_match(target.name, std::regex("[A-Za-z_][A-Za-z0-9_]*")) ||
        directory == root || !within(root, directory) || directory != fs::weakly_canonical(directory) ||
        !fs::is_directory(directory) || !std::regex_match(entry, std::regex("[A-Za-z0-9_./+-]+")) ||
        relative.is_absolute() || relative != relative.lexically_normal() ||
        std::find(relative.begin(), relative.end(), "..") != relative.end() ||
        relative.extension() != ".h")
        fail("--module-header requires a portable relative C header in the public header directory.");
    auto path = directory;
    for (const auto &part : relative) {
        if (part == ".") fail("--module-header must not contain dot components.");
        if (!fs::is_directory(path)) fail("--module-header parent is not a directory.");
        const auto entries = fs::directory_iterator(path);
        if (std::none_of(entries, fs::directory_iterator(), [&](const auto &file) {
                return file.path().filename() == part;
            }))
            fail("--module-header requires exact filename spelling: " + entry);
        path /= part;
        if (fs::is_symlink(fs::symlink_status(path)))
            fail("--module-header must not traverse symlinks.");
    }
    if (!fs::is_regular_file(path))
        fail("--module-header does not exist in the public header directory: " + entry);
    for (const auto &file : fs::directory_iterator(directory)) {
        auto name = file.path().filename().string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == "module.modulemap" || name == "module.map")
            fail("--module-header refuses to replace an existing Clang module map.");
    }
    return "module " + target.name + " {\n  header " + swift(entry) + "\n  export *\n}\n";
}

void write_source_package_files(const SourcePackageFiles &files, const std::string &output) {
    const auto &root = files.root;
    const auto &manifest = files.manifest;
    const auto &auxiliary = files.auxiliary;
    const auto &header_root = files.header_root;
    const auto &private_product_directory = files.private_product_directory;
    const bool needs_auxiliary = files.needs_auxiliary;
    const bool narrow_public_graph = files.narrow_public_graph;
    const bool narrow_public_cxx = files.narrow_public_cxx;
    const bool generate_module = files.generate_module;
    const bool export_headers = files.export_headers;
    const auto &modulemap = files.modulemap;
    const auto &umbrella_name = files.umbrella_name;
    const auto &selected_id = files.selected_id;
    const auto &exports = files.exports;
    const auto &converted = files.converted;
    const auto &staged_public_headers = files.staged_public_headers;
    const auto &public_roots = files.public_roots;
    const auto &narrow_header_parents = files.narrow_layout.header_parents;
    const auto &narrow_module_maps = files.narrow_layout.module_maps;
    const auto &private_parents = files.narrow_layout.private_parents;
    const auto &private_copies = files.narrow_layout.private_copies;
    const auto &private_product_facades = files.private_product_facades;
    const auto write_public_headers = [&](const std::string &id, const Target &target,
                                          const std::map<fs::path, fs::path> &headers) {
        if (!fs::create_directory(target.headers)) fail("Cannot reserve the public header directory.");
        std::string map = "module " + target.name + " {\n";
        if (narrow_public_cxx) map += "  requires cplusplus\n";
        std::string umbrella = "#pragma once\n";
        for (const auto &[relative, source] : headers) {
            const auto destination = target.headers / relative;
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination);
            if (files.plain_installed_headers) continue;
            map += "  textual header " + swift(relative.generic_string()) + "\n";
            if (public_roots.count(id)) umbrella += "#include " + swift(relative.generic_string()) + "\n";
        }
        if (files.plain_installed_headers) {
            write_ambiguous_umbrella_map(target.headers, target.name, headers, !target.cxx);
            return;
        }
        if (public_roots.count(id)) {
            create_file(target.headers / umbrella_name, umbrella);
            map += "  header " + swift(umbrella_name) + "\n  export *\n";
        }
        create_file(target.headers / "module.modulemap", map + "}\n");
    };
    if (!needs_auxiliary) {
        // Generated only in the new staging tree, whose transaction handles rollback.
        for (const auto &[key, parent] : narrow_header_parents)
            if (!fs::create_directory(parent))
                fail("Cannot reserve a narrow dependency header directory.");
        if (!private_product_facades.empty()) {
            if (!fs::create_directory(private_product_directory))
                fail("Cannot reserve the private product facade directory.");
            for (const auto &[id, facade_id] : private_product_facades) {
                const auto directory = root / converted.at(facade_id).directory;
                if (!fs::create_directory(directory))
                    fail("Cannot reserve a private product facade target directory.");
                create_file(directory / (converted.at(facade_id).cxx ? "shim.cpp" : "shim.c"),
                        "typedef int cmake2spm_private_product_translation_unit;\n");
            }
        }
        if (narrow_public_graph)
            for (const auto &[id, headers] : staged_public_headers)
                write_public_headers(id, converted.at(id), headers);
        for (const auto &parent : private_parents)
            if (!fs::create_directory(parent))
                fail("Cannot reserve the scoped PRIVATE header staging directory.");
        for (const auto &[destination, source] : private_copies) {
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination);
        }
        for (const auto &[map, name] : narrow_module_maps) {
            if ((files.narrow_hidden_target_count > 1 || files.has_private_nodes) &&
                !fs::create_directory(map.parent_path()))
                fail("Cannot reserve the narrow PRIVATE dependency module map directory.");
            create_file(map, "module " + name + " {}\n");
        }
        create_file(manifest, output);
        return;
    }
    if (!fs::create_directory(auxiliary)) fail("SwiftPMHeaders already exists; refusing to overwrite it.");
    try {
        if (generate_module) create_file(auxiliary / "module.modulemap", modulemap);
        if (export_headers) {
            fs::create_directory(header_root);
            for (const auto &[name, path] : exports) {
                const auto destination = header_root / name;
                fs::create_directories(destination.parent_path());
                fs::copy_file(path, destination);
            }
            const auto owner = converted.find(selected_id);
            if (!files.public_header_preludes.empty()) {
                if (owner == converted.end()) fail("Missing public header prelude owner.");
                write_prelude_modulemap(owner->second, header_root, exports, files.public_header_preludes);
            } else {
                write_ambiguous_umbrella_map(header_root, header_root.filename().string(), exports,
                                             owner != converted.end() && !owner->second.cxx);
            }
        }
        for (const auto &[id, target] : converted) {
            if (const auto staged = staged_public_headers.find(id); staged != staged_public_headers.end()) {
                write_public_headers(id, target, staged->second);
            } else if (files.multiple_products ? !target.executable && target.headers.parent_path() == auxiliary
                                           : id != selected_id) {
                fs::create_directory(target.headers);
                create_file(target.headers / "module.modulemap", "module " + target.name + " {}\n");
            }
        }
        create_file(manifest, output);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(auxiliary, ignored);
        throw;
    }
}

} // namespace cmake2spm
