#include "installed_header_layout.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {
namespace {

// A build include can also be a CMake binary directory. Ignore only
// recognizable configuration metadata; unlisted compilation inputs are not
// inferred merely because the directory is searched by the compiler.
bool exact_build_headers(const fs::path &directory, std::set<fs::path> expected,
                         const std::set<fs::path> &install_metadata) {
    static const std::set<std::string> metadata_names{
        "Makefile", "build.ninja", "CMakeCache.txt", "cmake_install.cmake", "compile_commands.json",
        ".ninja_deps", ".ninja_log", "cmake2spm-configure-trace.jsonl"};
    for (const auto &item : fs::recursive_directory_iterator(directory)) {
        const auto path = item.path();
        const auto relative = path.lexically_relative(directory);
        const auto type = item.symlink_status().type();
        if (type == fs::file_type::directory) continue;
        if (type != fs::file_type::regular) return false;
        if (expected.erase(path)) continue;
        const auto first = *relative.begin();
        if (first == "CMakeFiles" || first == ".cmake") {
            if (header_extension(path) || path.extension() == ".inc" || path.extension() == ".inl" ||
                path.extension() == ".ipp" || path.extension() == ".tcc") return false;
            continue;
        }
        if (install_metadata.count(path) ||
            (relative.parent_path().empty() && metadata_names.count(path.filename().string()))) continue;
        return false;
    }
    return expected.empty();
}


} // namespace

// Some C libraries expose no CMake INTERFACE include directories. Their
// configure step instead copies installed source headers into a public build
// include directory and places private configured headers in a second one.
// Infer only when all searched inputs and the actual copies are accounted for.
std::optional<InstalledHeaderPlan> infer_mirrored_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &build_dir) {
    if (includes.size() != 2 || populated(target, "interfaceIncludes")) return {};
    std::set<fs::path> roots;
    for (const auto &include : includes) {
        const fs::path dir(include.at("path").get<std::string>());
        if (!ordinary_installed_include(include) || dir != fs::canonical(dir) || !fs::is_directory(dir) ||
            dir.parent_path() != build_dir || !roots.insert(dir).second ||
            exists_any(root / dir.lexically_relative(build_root))) return {};
    }
    std::set<fs::path> listed, built;
    bool compiled = false;
    for (const auto &source : target.at("sources")) {
        const auto file = root / source.at("path").get<std::string>();
        if (file != fs::canonical(file) || !fs::is_regular_file(file) ||
            source.value("isGenerated", false) || !listed.insert(file).second) return {};
        if (within(build_root, file)) {
            if (source.contains("compileGroupIndex") || !roots.count(file.parent_path()) ||
                file.extension() != ".h") return {};
            built.insert(file);
        } else if (!within(source_dir, file)) return {};
        if (source.contains("compileGroupIndex")) {
            if (source.at("compileGroupIndex") != 0 || file.extension() != ".c" ||
                within(build_root, file)) return {};
            compiled = true;
        }
    }
    if (!compiled) return {};
    InstalledHeaderPlan plan;
    std::optional<fs::path> public_dir;
    std::set<fs::path> source_headers, public_built;
    std::set<std::string> names;
    for (const auto &path : headers) {
        const auto file = root / path.get<std::string>();
        if (!listed.count(file) || file.extension() != ".h") return {};
        auto name = file.filename().generic_string();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!names.insert(name).second) return {};
        if (built.count(file)) {
            if (public_dir && *public_dir != file.parent_path()) return {};
            public_dir = file.parent_path();
            public_built.insert(file);
            plan.exported.push_back(file.lexically_relative(build_root).generic_string());
        } else {
            source_headers.insert(file);
            plan.exported.push_back(file.lexically_relative(root).generic_string());
        }
    }
    if (!public_dir || public_built.empty() || source_headers.empty()) return {};
    const auto private_dir = *std::find_if(roots.begin(), roots.end(),
                                           [&](const auto &dir) { return dir != *public_dir; });
    std::set<fs::path> copies, private_built;
    for (const auto &file : source_headers) {
        const auto copy = *public_dir / file.filename();
        if (listed.count(copy) || !archives_match(file, copy) || !copies.insert(copy).second) return {};
    }
    for (const auto &file : built) {
        if (file.parent_path() == private_dir) private_built.insert(file);
        else if (!public_built.count(file)) return {};
    }
    if (private_built.empty()) return {};
    public_built.insert(copies.begin(), copies.end());
    // No unlisted files in either searched directory, including subdirectories.
    const auto exact = [](const fs::path &dir, std::set<fs::path> expected) {
        for (const auto &item : fs::directory_iterator(dir))
            if (item.symlink_status().type() != fs::file_type::regular || !expected.erase(item.path()))
                return false;
        return expected.empty();
    };
    if (!exact(*public_dir, public_built) || !exact(private_dir, private_built)) return {};
    built.insert(copies.begin(), copies.end());
    for (const auto &file : built)
        plan.generated.push_back(file.lexically_relative(build_root).generic_string());
    std::sort(plan.generated.begin(), plan.generated.end());
    std::sort(plan.exported.begin(), plan.exported.end());
    return plan;
}


std::optional<InstalledHeaderPlan> infer_direct_configured_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &build_dir, const std::set<fs::path> &install_metadata) {
    // Require both the source and configure directory to be the exact
    // public include roots, and the C compiler to use just those roots.
    const std::set<fs::path> include_roots{source_dir, build_dir};
    const auto matches_roots = [&](const Json &includes) {
        std::set<fs::path> seen;
        for (const auto &include : includes) {
            const fs::path raw(include.at("path").get<std::string>());
            if (!ordinary_installed_include(include) || raw != fs::canonical(raw) || !include_roots.count(raw) ||
                !seen.insert(raw).second) return false;
        }
        return seen == include_roots;
    };
    if (!matches_roots(target.at("interfaceIncludes")) || !matches_roots(includes))
        return {};
    InstalledHeaderPlan plan;
    std::set<fs::path> generated;
    std::set<std::string> names;
    for (const auto &path : headers) {
        const fs::path raw(path.get<std::string>());
        const auto file = root / raw;
        if (file != fs::canonical(file) || !fs::is_regular_file(file) ||
            !include_roots.count(file.parent_path()) || file.extension() != ".h") return {};
        auto name = file.filename().generic_string();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!names.insert(name).second) return {};
        if (within(build_root, file)) {
            const auto relative = file.lexically_relative(build_root);
            const auto mirror = root / relative;
            if (exists_any(mirror) || mirror != fs::weakly_canonical(mirror) || !generated.insert(file).second)
                return {};
            plan.generated.push_back(relative.generic_string());
            plan.exported.push_back(relative.generic_string());
        } else {
            if (!within(root, file)) return {};
            plan.exported.push_back(file.lexically_relative(root).generic_string());
        }
    }
    if (generated.empty() || !exact_build_headers(build_dir, generated, install_metadata)) return {};
    bool compiled = false;
    for (const auto &source : target.at("sources")) {
        const auto file = root / source.at("path").get<std::string>();
        if (file != fs::canonical(file) || !fs::is_regular_file(file) || source.value("isGenerated", false))
            return {};
        if (within(build_root, file)) {
            if (source.contains("compileGroupIndex") || !generated.count(file)) return {};
        } else if (!within(root, file)) return {};
        if (source.contains("compileGroupIndex")) {
            if (source.at("compileGroupIndex") != 0 || file.extension() != ".c") return {};
            compiled = true;
        }
    }
    if (!compiled) return {};
    std::sort(plan.generated.begin(), plan.generated.end());
    std::sort(plan.exported.begin(), plan.exported.end());
    return plan;
}

// A sole root library can place its public and implementation files in one
// direct source subdirectory, while configure writes public headers at the
// binary root. Prove the exact directory ownership before reusing the
// same source/build root and installed-member checks.
std::optional<InstalledHeaderPlan> infer_subdirectory_configured_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &build_root,
    const std::set<fs::path> &install_metadata) {
    const auto &interface_includes = target.at("interfaceIncludes");
    if (interface_includes.size() != 2) return {};
    fs::path source_include;
    bool build_include = false;
    for (const auto &include : interface_includes) {
        const fs::path path(include.at("path").get<std::string>());
        if (!ordinary_installed_include(include) || path != fs::canonical(path) ||
            !fs::is_directory(path)) return {};
        if (path == build_root) {
            if (build_include) return {};
            build_include = true;
        } else {
            if (!source_include.empty() || path.parent_path() != root) return {};
            source_include = path;
        }
    }
    if (!build_include || source_include.empty()) return {};
    bool public_source = false, public_generated = false;
    for (const auto &item : headers) {
        const auto path = root / item.get<std::string>();
        if (path.parent_path() == source_include) public_source = true;
        else if (path.parent_path() == build_root) public_generated = true;
        else return {};
    }
    if (!public_source || !public_generated) return {};
    for (const auto &source : target.at("sources")) {
        const auto path = root / source.at("path").get<std::string>();
        if (source.contains("compileGroupIndex")) {
            if (path.parent_path() != source_include) return {};
        } else if (path.parent_path() != source_include && path.parent_path() != build_root) return {};
    }
    return infer_direct_configured_install_headers(target, headers, includes, root, source_include,
                                                    build_root, build_root, install_metadata);
}

} // namespace cmake2spm
