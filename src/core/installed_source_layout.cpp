#include "installed_header_layout.hpp"
#include "header_dependency_closure.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {

std::optional<InstalledHeaderPlan> infer_source_only_install_headers(
    const Json &target, const Json &headers, const Json &group,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &header_destination) {
    const auto language = group.value("language", "");
    if (language != "C" && language != "CXX") return {};
    const auto includes = group.value("includes", Json::array());
    const auto interface = target.value("interfaceIncludes", Json::array());
    const auto same_root = [&](const Json &entries) {
        return entries.size() == 1 && ordinary_installed_include(entries.at(0)) &&
            fs::path(entries.at(0).at("path").get<std::string>()) == source_dir;
    };
    // An interface path equal to the package root cannot be SwiftPM's public
    // header directory. Use the exact installed list instead. Other existing
    // interface include paths keep their ordinary discovery behavior.
    if (!interface.empty()) {
        if (source_dir != root || !same_root(interface) || !same_root(includes)) return {};
    } else if (includes.size() > 1 || (!includes.empty() && !same_root(includes))) {
        return {};
    }
    // Keep the initial C++ path narrow: one root include directory, and use
    // normal compile-settings validation to retain the evaluated C++ mode.
    if (language == "CXX" && (interface.empty() || source_dir != root)) return {};
    const auto install_relative = header_destination.lexically_relative("include");
    if (language == "CXX" && (install_relative.empty() || !within("include", header_destination)))
        return {};
    const auto compiled_extension = [&](const fs::path &file) {
        if (language == "C") return file.extension() == ".c";
        return file.extension() == ".cpp" || file.extension() == ".cc" || file.extension() == ".cxx";
    };
    std::set<fs::path> listed, compiled;
    for (const auto &source : target.at("sources")) {
        const auto file = root / source.at("path").get<std::string>();
        if (file != fs::canonical(file) || !fs::is_regular_file(file) || !within(source_dir, file) ||
            within(build_root, file) || source.value("isGenerated", false) || !listed.insert(file).second)
            return {};
        if (source.contains("compileGroupIndex")) {
            if (source.at("compileGroupIndex") != 0 || !compiled_extension(file)) return {};
            compiled.insert(file);
        }
    }
    if (compiled.empty()) return {};
    InstalledHeaderPlan plan;
    std::set<std::string> names;
    for (const auto &path : headers) {
        const auto file = root / path.get<std::string>();
        if (!listed.count(file) || compiled.count(file) ||
            (language == "C" ? file.extension() != ".h" : !header_extension(file)))
            return {};
        // A source-root public include may expose a namespaced installed
        // header path. Retain that path only when CMake's explicit install
        // destination matches the source-relative parent exactly.
        if (language == "C") {
            if (file.parent_path() != source_dir) return {};
        } else if (file.parent_path().lexically_relative(source_dir) != install_relative) return {};
        auto name = file.filename().generic_string();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!names.insert(name).second) return {};
        const auto relative = file.lexically_relative(root);
        if (language == "CXX" && !relative.parent_path().empty()) {
            if (!std::regex_match(relative.generic_string(), std::regex("[A-Za-z0-9_./+-]+"))) return {};
            plan.exported.push_back(relative.generic_string() + "=" + relative.generic_string());
        } else plan.exported.push_back(relative.generic_string());
    }
    if (plan.exported.empty()) return {};
    std::sort(plan.exported.begin(), plan.exported.end());
    return plan;
}


// A nested CMake project may compile files in a sibling library directory.
// Prefer its explicit installed header list to exposing every header in the
// evaluated build-interface include directory. Never resolve outside the
// staged checkout or through a symlink, including CMake's literal "../".
std::optional<InstalledHeaderPlan> infer_nested_source_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &cmake_root, const fs::path &build_root) {
    const auto &interface = target.at("interfaceIncludes");
    if (interface.size() != 1 || includes.size() != 1 ||
        !ordinary_installed_include(interface.at(0)) || !ordinary_installed_include(includes.at(0))) return {};
    const auto resolve = [&](const fs::path &path) -> std::optional<fs::path> {
        const auto raw = cmake_root / path;
        if (!within(root, raw)) return {};
        auto cursor = root;
        for (const auto &component : raw.lexically_relative(root)) {
            if (component == ".") continue;
            if (component == "..") {
                if (cursor == root) return {};
                cursor = cursor.parent_path();
            } else {
                cursor /= component;
                if (fs::is_symlink(fs::symlink_status(cursor))) return {};
            }
        }
        const auto canonical = fs::canonical(raw);
        if (cursor != canonical || raw.lexically_normal() != canonical ||
            !within(root, canonical) || within(build_root, canonical)) return {};
        return canonical;
    };
    const auto public_root = resolve(interface.at(0).at("path").get<std::string>());
    const auto compile_root = resolve(includes.at(0).at("path").get<std::string>());
    if (!public_root || !compile_root || *public_root != *compile_root ||
        !fs::is_directory(*public_root) || *public_root == root ||
        within(cmake_root, *public_root) || within(*public_root, cmake_root))
        return {};
    std::set<fs::path> sources;
    bool compiled = false;
    for (const auto &source : target.at("sources")) {
        const auto file = resolve(source.at("path").get<std::string>());
        if (!file || !fs::is_regular_file(*file) || file->parent_path() != *public_root ||
            source.value("isGenerated", false) || !sources.insert(*file).second) return {};
        if (source.contains("compileGroupIndex")) {
            if (source.at("compileGroupIndex") != 0 || file->extension() != ".c") return {};
            compiled = true;
        } else if (file->extension() != ".h") return {};
    }
    if (!compiled) return {};
    std::set<fs::path> installed;
    for (const auto &path : headers) {
        const auto file = resolve(path.get<std::string>());
        if (!file || !fs::is_regular_file(*file) || file->parent_path() != *public_root ||
            file->extension() != ".h" || !installed.insert(*file).second)
            return {};
    }
    const auto closure = flat_c_header_closure(*public_root, installed);
    if (!closure) return {};
    InstalledHeaderPlan plan;
    for (const auto &file : *closure)
        plan.exported.push_back(file.lexically_relative(root).generic_string());
    std::sort(plan.exported.begin(), plan.exported.end());
    return plan;
}

} // namespace cmake2spm
