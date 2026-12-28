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

std::optional<std::vector<fs::path>> private_fetched_headers(
    const Json &consumer, const Json &link, const Json &producer, const fs::path &source_root) {
    if (!link.contains("id") || link.contains("fragment") || !is_direct_link(consumer, link) ||
        producer.value("type", "") != "STATIC_LIBRARY" || producer.value("imported", false))
        return {};
    const auto id = link.at("id").get<std::string>();
    const auto own_edge = [&](const char *key) {
        const auto edges = consumer.value(key, Json::array());
        return std::count_if(edges.begin(), edges.end(), [&](const Json &edge) {
            return !edge.contains("fragment") && !edge.contains("fromDependency") &&
                edge.value("id", "") == id && edge.contains("backtrace") &&
                edge.at("backtrace") == link.at("backtrace");
        }) == 1;
    };
    if (!own_edge("compileDependencies") || !own_edge("interfaceLinkLibraries")) return {};
    for (const auto &edge : consumer.value("interfaceCompileDependencies", Json::array()))
        if (edge.value("id", "") == id) return {};
    // The actual exported include path must belong to the verified fetched
    // source root. Generated, system or inherited include roots require
    // other proofs and are not inferred here.
    std::vector<fs::path> result;
    std::set<fs::path> seen;
    for (const auto &include : producer.value("interfaceIncludes", Json::array())) {
        const fs::path path = include.value("path", "");
        if (!path.is_absolute() || !ordinary_root(include, path) || !within(source_root, path) ||
            !fs::is_directory(path) || fs::canonical(path) != path || !seen.insert(path).second)
            return {};
        result.push_back(path);
    }
    if (populated(producer, "interfaceCompileDependencies")) return {};
    return result;
}

struct PublicNode {
    fs::path headers;
    // Depth-first CMake link order, with the first occurrence of each
    // public provider retained across diamonds.
    Strings closure;
};

bool disjoint_headers(const std::map<std::string, PublicNode> &nodes,
                      const std::set<fs::path> &private_roots, bool cxx) {
    std::set<fs::path> roots;
    std::set<std::string> files, directories;
    const std::regex relative_name("[A-Za-z0-9_./+-]+");
    const auto scan = [&](const fs::path &directory, bool public_only) {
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
            if (!entry.is_regular_file() ||
                (public_only && (cxx ? !header_extension(entry.path()) : entry.path().extension() != ".h")) ||
                directories.count(name) || !files.insert(name).second) return false;
            ++count;
        }
        return !public_only || count != 0;
    };
    for (const auto &[id, node] : nodes)
        if (!scan(node.headers, true)) return false;
    for (const auto &directory : private_roots)
        if (!scan(directory, false)) return false;
    return true;
}

} // namespace

bool proven_fetched_graph_public_source_links(const std::string &root,
    const std::set<std::string> &published,
    const std::function<Json(const std::string &)> &read_target,
    const std::function<fs::path(const Json &)> &read_headers,
    const std::function<std::optional<fs::path>(const std::string &)> &read_fetched_root) {
    std::map<std::string, PublicNode> nodes;
    std::set<std::string> active;
    std::set<fs::path> private_roots;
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
        // Preserve the actual link order, including private fetched links
        // interspersed between public local links.
        const auto links = target.value("linkLibraries", Json::array());
        std::set<std::string> direct;
        for (const auto &link : links) {
            const auto child = link.value("id", "");
            if (published.count(child) &&
                (!is_proven_public_source_link(target, link) || !direct.insert(child).second))
                return false;
        }
        if (target.value("interfaceCompileDependencies", Json::array()).size() != direct.size())
            return false;
        std::set<std::string> inherited;
        std::vector<std::pair<fs::path, std::size_t>> expected;
        std::set<fs::path> local_private;
        if (!direct.empty()) {
            for (const auto &link : links) {
                const auto child = link.value("id", "");
                if (direct.count(child)) {
                    if (!visit(child)) return false;
                    const auto site = link.at("backtrace").get<std::size_t>();
                    for (const auto &owner : nodes.at(child).closure)
                        if (inherited.insert(owner).second) {
                            node.closure.push_back(owner);
                            expected.emplace_back(nodes.at(owner).headers, site);
                        }
                    continue;
                }
                if (child.empty() || !read_fetched_root) return false;
                const auto fetched_root = read_fetched_root(child);
                if (!fetched_root) return false;
                const auto includes = private_fetched_headers(target, link, read_target(child), *fetched_root);
                if (!includes) return false;
                const auto site = link.at("backtrace").get<std::size_t>();
                for (const auto &path : *includes) {
                    if (!local_private.insert(path).second) return false;
                    private_roots.insert(path);
                    expected.emplace_back(path, site);
                }
            }
            const auto includes = target.at("compileGroups").at(0).value("includes", Json::array());
            if (includes.size() != expected.size() + 1 ||
                !ordinary_root(includes.at(0), node.headers)) return false;
            for (std::size_t i = 0; i < expected.size(); ++i) {
                const auto &[path, site] = expected[i];
                const auto &include = includes.at(i + 1);
                if (!ordinary_root(include, path) || !include.contains("backtrace") ||
                    include.at("backtrace") != site) return false;
            }
        }
        active.erase(id);
        nodes.emplace(id, std::move(node));
        return true;
    };
    return visit(root) && nodes.at(root).closure.size() > 1 && disjoint_headers(nodes, private_roots, *dialect != "c");
}

} // namespace cmake2spm
