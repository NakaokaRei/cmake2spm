#include "forwarded_source_graph.hpp"

#include <algorithm>
#include <map>

namespace cmake2spm {

std::optional<std::set<std::string>> prove_forwarded_source_graph(
    const std::string &root, const std::function<std::optional<Json>(const std::string &)> &read_target) {
    std::set<std::string> active;
    std::map<std::string, std::set<std::string>> complete;
    std::function<bool(const std::string &)> visit = [&](const std::string &id) {
        if (complete.count(id)) return true;
        if (!active.insert(id).second) return false;
        const auto candidate = read_target(id);
        if (!candidate || candidate->value("type", "") != "STATIC_LIBRARY" ||
            candidate->value("imported", false)) return false;
        const auto &node = *candidate;
        for (const auto *field : {"orderDependencies", "fileDependencies", "objectDependencies",
                                  "archive", "link", "interfaceCompileDependencies",
                                  "linkDirectories", "interfaceLinkDirectories", "linkOptions", "interfaceLinkOptions"})
            if (populated(node, field)) return false;

        const auto links = node.value("linkLibraries", Json::array());
        const auto exported = node.value("interfaceLinkLibraries", Json::array());
        const auto compile = node.value("compileDependencies", Json::array());
        if (links.size() != exported.size()) return false;
        std::map<std::string, Json> direct;
        bool math = false;
        for (const auto &edge : links) {
            if (!is_direct_link(node, edge)) return false;
            if (std::count(exported.begin(), exported.end(), edge) != 1) return false;
            if (edge.contains("id") && !edge.contains("fragment")) {
                if (std::count(compile.begin(), compile.end(), edge) != 1 ||
                    !direct.emplace(edge.at("id").get<std::string>(), edge.at("backtrace")).second)
                    return false;
            } else if (!edge.contains("id") && (edge.value("fragment", "") == "m" ||
                                               edge.value("fragment", "") == "-lm")) {
                if (math) return false;
                math = true;
            } else return false;
        }
        if (compile.size() != direct.size()) return false;
        std::set<std::string> reachable;
        for (const auto &[child, site] : direct) {
            if (!visit(child)) return false;
            reachable.insert(child);
            reachable.insert(complete.at(child).begin(), complete.at(child).end());
        }
        std::set<std::string> dependencies;
        for (const auto &edge : node.value("dependencies", Json::array())) {
            const auto child = edge.value("id", "");
            if (edge.contains("fragment") || edge.contains("fromDependency") ||
                !edge.contains("backtrace") || !dependencies.insert(child).second)
                return false;
            if (std::none_of(direct.begin(), direct.end(), [&](const auto &link) {
                    return edge.at("backtrace") == link.second &&
                           (child == link.first || complete.at(link.first).count(child));
                })) return false;
        }
        for (const auto &[child, site] : direct)
            if (!dependencies.count(child)) return false;
        active.erase(id);
        complete.emplace(id, std::move(reachable));
        return true;
    };
    if (!visit(root)) return {};
    return complete.at(root);
}

} // namespace cmake2spm
