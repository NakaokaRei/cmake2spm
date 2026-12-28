#include "fetched_public_headers.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {
namespace {

std::optional<std::string> ordinary_source_dialect(const Json &node) {
    const auto groups = node.value("compileGroups", Json::array());
    if (node.value("type", "") != "STATIC_LIBRARY" || groups.size() != 1 ||
        populated(node, "interfaceDefines") || populated(node, "interfaceCompileOptions") ||
        populated(node, "objectDependencies") || populated(node, "orderDependencies")) return {};
    const auto &group = groups.at(0);
    const auto language = group.value("language", "");
    if (language != "C" && language != "CXX") return {};
    // Public compiler settings are not separately exposed consistently in
    // File API. Reject evaluated definitions or unexpected compiler flags.
    if (populated(group, "defines") || populated(group, "precompileHeaders") ||
        populated(group, "sysroot")) return {};
    Strings flags;
    for (const auto &fragment : group.value("compileCommandFragments", Json::array())) {
        const auto tokens = split_flags(fragment.at("fragment").get<std::string>());
        flags.insert(flags.end(), tokens.begin(), tokens.end());
    }
    strip_native_arch(flags);
    if (language == "C") return flags.empty() ? std::optional<std::string>{"c"} : std::nullopt;
    const auto standard = group.value("languageStandard", Json::object()).value("standard", "");
    if ((standard != "17" && standard != "20") ||
        std::count(flags.begin(), flags.end(), "-std=c++" + standard) != 1) return {};
    const auto dialect = consume_compile_standard(flags, true, standard, node.value("name", ""));
    if (!flags.empty() || (dialect != "cxx17" && dialect != "cxx20")) return {};
    return dialect;
}

bool ordinary_root(const Json &include, const fs::path &path) {
    return !include.value("isSystem", false) && !include.contains("languages") &&
        fs::path(include.value("path", "")) == path;
}

struct PublicNode {
    fs::path headers;
    // Depth-first CMake link order, with the first occurrence of each
    // public provider retained across diamonds.
    Strings closure;
};

bool disjoint_headers(const std::map<std::string, PublicNode> &nodes, bool cxx) {
    std::set<fs::path> roots;
    std::set<std::string> files, directories;
    const std::regex relative_name("[A-Za-z0-9_./+-]+");
    for (const auto &[id, node] : nodes) {
        const auto &directory = node.headers;
        if (!fs::is_directory(directory) || fs::is_symlink(directory) ||
            std::any_of(roots.begin(), roots.end(), [&](const auto &other) {
                return within(directory, other) || within(other, directory);
            })) return false;
        roots.insert(directory);
        std::size_t count = 0;
        for (const auto &entry : fs::recursive_directory_iterator(directory)) {
            if (entry.is_symlink()) return false;
            auto name = entry.path().lexically_relative(directory).generic_string();
            if (!std::regex_match(name, relative_name)) return false;
            std::transform(name.begin(), name.end(), name.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (entry.is_directory()) {
                if (files.count(name)) return false;
                directories.insert(name);
                continue;
            }
            if (!entry.is_regular_file() || (cxx ? !header_extension(entry.path()) : entry.path().extension() != ".h") ||
                directories.count(name) || !files.insert(name).second) return false;
            ++count;
        }
        if (!count) return false;
    }
    return true;
}

} // namespace

bool proven_fetched_graph_public_source_links(const std::string &root,
    const std::set<std::string> &published,
    const std::function<Json(const std::string &)> &read_target,
    const std::function<fs::path(const Json &)> &read_headers) {
    std::map<std::string, PublicNode> nodes;
    std::set<std::string> active;
    std::optional<std::string> dialect;
    std::function<bool(const std::string &)> visit;
    visit = [&](const std::string &id) {
        if (!published.count(id) || active.count(id)) return false;
        if (nodes.count(id)) return true;
        active.insert(id);
        const auto target = read_target(id);
        const auto mode = ordinary_source_dialect(target);
        if (!mode || (dialect && *dialect != *mode)) return false;
        dialect = mode;
        PublicNode node{read_headers(target), {id}};
        std::vector<std::pair<std::string, std::size_t>> direct;
        std::set<std::string> distinct;
        bool nonlocal = false;
        for (const auto &link : target.value("linkLibraries", Json::array())) {
            const auto child = link.value("id", "");
            if (!published.count(child)) {
                nonlocal = true; // Existing converter proves PRIVATE fetched leaf links.
                continue;
            }
            if (!is_proven_public_source_link(target, link) || !distinct.insert(child).second)
                return false;
            direct.emplace_back(child, link.at("backtrace").get<std::size_t>());
        }
        // Leaves may link fetched dependencies privately. Nonleaves must
        // contain only proven local PUBLIC links in this initial subset.
        if ((!direct.empty() && nonlocal) ||
            target.value("interfaceCompileDependencies", Json::array()).size() != direct.size())
            return false;
        std::map<std::string, std::size_t> inherited;
        for (const auto &[child, site] : direct) {
            if (!visit(child)) return false;
            for (const auto &owner : nodes.at(child).closure)
                if (inherited.emplace(owner, site).second) node.closure.push_back(owner);
        }
        if (!direct.empty()) {
            const auto includes = target.at("compileGroups").at(0).value("includes", Json::array());
            if (includes.size() != node.closure.size() ||
                !ordinary_root(includes.at(0), node.headers)) return false;
            for (std::size_t i = 1; i < node.closure.size(); ++i) {
                const auto &owner = node.closure[i];
                const auto &include = includes.at(i);
                if (!ordinary_root(include, nodes.at(owner).headers) ||
                    !include.contains("backtrace") ||
                    include.at("backtrace") != inherited.at(owner)) return false;
            }
        }
        active.erase(id);
        nodes.emplace(id, std::move(node));
        return true;
    };
    return visit(root) && nodes.at(root).closure.size() > 1 && disjoint_headers(nodes, *dialect != "c");
}

} // namespace cmake2spm
