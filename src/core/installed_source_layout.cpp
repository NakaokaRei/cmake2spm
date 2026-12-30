#include "installed_header_layout.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <sstream>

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

namespace {

// The install list is the API boundary, but it can omit a header that
// an installed header itself includes (LZ4's compatibility header is one
// example). Follow simple literal quoted includes in the same proven
// directory only. Do not copy unrelated implementation headers.
bool include_local_header_dependencies(const fs::path &root, const fs::path &directory,
                                       InstalledHeaderPlan &plan, std::set<std::string> &names) {
    static const std::regex directive(R"(^[ \t]*#[ \t]*include\b)");
    static const std::regex quoted(R"rx(^[ \t]*#[ \t]*include[ \t]*"([A-Za-z0-9_.+-]+\.h)"[ \t\r]*$)rx");
    static const std::regex system(R"(^[ \t]*#[ \t]*include[ \t]*<([^>]+)>[ \t\r]*$)");
    // Process physical lines after removing comments and spliced newlines.
    // Keep quoted/character literals intact, so comment examples cannot
    // contribute a false dependency.
    for (std::size_t i = 0; i < plan.exported.size(); ++i) {
        const auto file = root / plan.exported[i];
        std::ifstream input(file, std::ios::binary);
        if (!input) return false;
        std::string bytes((std::istreambuf_iterator<char>(input)), {});
        bytes = std::regex_replace(bytes, std::regex(R"(\\\r?\n)"), "");
        std::string clean;
        bool block = false, line = false, escaped = false;
        char literal = 0;
        for (std::size_t j = 0; j < bytes.size(); ++j) {
            const char c = bytes[j], next = j + 1 < bytes.size() ? bytes[j + 1] : '\0';
            if (line) {
                if (c == '\n') { clean += c; line = false; }
            } else if (block) {
                if (c == '*' && next == '/') { block = false; ++j; clean += ' '; }
                else if (c == '\n') clean += c;
            } else if (literal) {
                clean += c;
                if (escaped) escaped = false;
                else if (c == '\\') escaped = true;
                else if (c == literal) literal = 0;
            } else if (c == '/' && next == '*') {
                block = true; ++j; clean += ' ';
            } else if (c == '/' && next == '/') {
                line = true; ++j; clean += ' ';
            } else {
                clean += c;
                if (c == '"' || c == '\'') literal = c;
            }
        }
        if (block || literal) return false;
        std::istringstream lines(clean);
        for (std::string source; std::getline(lines, source);) {
            if (!std::regex_search(source, directive)) continue;
            std::smatch match;
            if (std::regex_match(source, match, system)) {
                const fs::path name(match[1].str());
                if (name.is_absolute() || name != name.lexically_normal() ||
                    std::find(name.begin(), name.end(), "..") != name.end() ||
                    exists_any(directory / name)) return false;
                continue;
            }
            if (!std::regex_match(source, match, quoted)) return false;
            const auto dependency = directory / match[1].str();
            if (dependency.extension() != ".h" ||
                dependency != fs::canonical(dependency) || !fs::is_regular_file(dependency)) return false;
            const auto relative = dependency.lexically_relative(root).generic_string();
            if (std::find(plan.exported.begin(), plan.exported.end(), relative) != plan.exported.end()) continue;
            auto folded = dependency.filename().generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!names.insert(folded).second) return false;
            plan.exported.push_back(relative);
        }
    }
    return true;
}

} // namespace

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
    InstalledHeaderPlan plan;
    std::set<std::string> names;
    for (const auto &path : headers) {
        const auto file = resolve(path.get<std::string>());
        if (!file || !fs::is_regular_file(*file) || file->parent_path() != *public_root ||
            file->extension() != ".h") return {};
        auto name = file->filename().generic_string();
        if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!names.insert(name).second) return {};
        plan.exported.push_back(file->lexically_relative(root).generic_string());
    }
    if (plan.exported.empty() || !include_local_header_dependencies(root, *public_root, plan, names)) return {};
    std::sort(plan.exported.begin(), plan.exported.end());
    return plan;
}

} // namespace cmake2spm
