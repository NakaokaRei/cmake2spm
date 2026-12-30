#include "installed_header_graph.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {
namespace {

bool direct_install(const Json &directory, const Json &installer) {
    const auto &trace = directory.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(installer.at("backtrace").get<std::size_t>());
    return node.contains("command") &&
        trace.at("commands").at(node.at("command").get<std::size_t>()) == "install";
}

std::optional<fs::path> relative_install(const fs::path &prefix, const fs::path &destination) {
    if (destination.empty() || destination != destination.lexically_normal() ||
        std::find(destination.begin(), destination.end(), "..") != destination.end()) return {};
    if (!destination.is_absolute()) return destination;
    if (!within(prefix, destination) || destination == prefix) return {};
    return destination.lexically_relative(prefix);
}

struct Owner {
    Json target;
    std::size_t index;
    std::set<fs::path> headers;
    std::set<std::string> dependencies;
    bool installed = false;
};

} // namespace

std::optional<TargetHeaderFiles> infer_installed_header_graph(
    const Json &configuration, const TargetSelection &selection,
    const std::set<std::string> &roots, const fs::path &reply, const fs::path &root) {
    try {
        if (roots.empty()) return {};
        const auto &first = selection.entries.at(*roots.begin());
        const auto directory_index = first.at("directoryIndex").get<std::size_t>();
        const auto &directory_entry = configuration.at("directories").at(directory_index);
        if (directory_entry.at("source") != "." || directory_entry.at("build") != "." ||
            !directory_entry.value("hasInstallRule", false)) return {};
        const auto directory = read_reply(reply_file(reply, directory_entry));
        if (directory.at("paths") != Json{{"source", "."}, {"build", "."}}) return {};
        std::map<std::string, Owner> owners;
        std::map<fs::path, std::string> source_owners, header_owners;
        std::set<std::string> public_names;
        std::optional<fs::path> prefix;
        for (const auto &index : directory_entry.at("targetIndexes")) {
            const auto i = index.get<std::size_t>();
            const auto &entry = configuration.at("targets").at(i);
            const auto id = entry.at("id").get<std::string>();
            const auto target = read_reply(reply_file(reply, entry));
            if (target.value("type", "") == "UTILITY") continue;
            if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false) ||
                target.at("id") != id || target.at("paths") != directory.at("paths") ||
                entry.at("directoryIndex") != directory_index) return {};
            for (const auto *key : {"link", "archive", "orderDependencies", "objectDependencies", "fileDependencies",
                                    "interfaceIncludes",
                                    "interfaceDefines", "interfaceCompileOptions", "interfaceSourceIndexes"})
                if (populated(target, key)) return {};
            const auto &groups = target.at("compileGroups");
            if (groups.size() != 1 || groups.at(0).value("language", "") != "C" ||
                populated(groups.at(0), "includes")) return {};
            const fs::path actual_prefix(target.at("install").at("prefix").at("path").get<std::string>());
            if (!actual_prefix.is_absolute() || actual_prefix != actual_prefix.lexically_normal() ||
                std::find(actual_prefix.begin(), actual_prefix.end(), "..") != actual_prefix.end() ||
                (prefix && actual_prefix != *prefix)) return {};
            prefix = actual_prefix;
            auto [owner_it, added] = owners.emplace(id, Owner{target, i, {}, {}, false});
            if (!added) return {};
            auto &owner = owner_it->second;
            bool compiled = false;
            for (const auto &source : target.at("sources")) {
                const auto file = root / source.at("path").get<std::string>();
                if (file != fs::canonical(file) || file.parent_path() != root || !fs::is_regular_file(file) ||
                    source.value("isGenerated", false) || !source_owners.emplace(file, id).second) return {};
                if (source.contains("compileGroupIndex")) {
                    if (source.at("compileGroupIndex") != 0 || file.extension() != ".c") return {};
                    compiled = true;
                } else {
                    if (file.extension() != ".h") return {};
                    auto name = file.filename().generic_string();
                    if (!std::regex_match(name, std::regex("[A-Za-z0-9_.+-]+"))) return {};
                    std::transform(name.begin(), name.end(), name.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (!public_names.insert(name).second || !header_owners.emplace(file, id).second ||
                        !owner.headers.insert(file).second) return {};
                }
            }
            if (!compiled || owner.headers.empty()) return {};
        }
        if (!prefix || owners.size() < 2) return {};
        // Every link must be an unambiguous direct PUBLIC in-tree dependency
        // or native math. The normal converter still validates actual links.
        for (auto &[id, owner] : owners) {
            const auto links = owner.target.value("linkLibraries", Json::array());
            if (links != owner.target.value("interfaceLinkLibraries", Json::array())) return {};
            bool math = false;
            std::map<std::string, Json> sites;
            for (const auto &link : links) {
                if (!is_direct_link(owner.target, link)) return {};
                if (link.contains("id") && !link.contains("fragment")) {
                    const auto dependency = link.at("id").get<std::string>();
                    if (dependency == id || !owners.count(dependency) || !owner.dependencies.insert(dependency).second ||
                        !sites.emplace(dependency, link.at("backtrace")).second) return {};
                } else if (!link.contains("id") && !link.contains("targetId") &&
                           link.value("fragment", "") == "m" && !math) math = true;
                else return {};
            }
            for (const auto *key : {"dependencies", "compileDependencies", "interfaceCompileDependencies"}) {
                const auto edges = owner.target.value(key, Json::array());
                if (edges.size() != sites.size()) return {};
                std::set<std::string> seen;
                for (const auto &edge : edges) {
                    const auto dependency = edge.at("id").get<std::string>();
                    const auto site = sites.find(dependency);
                    if (site == sites.end() || edge.at("backtrace") != site->second ||
                        edge.contains("fragment") || edge.contains("fromDependency") ||
                        !seen.insert(dependency).second) return {};
                }
            }
        }
        TargetHeaderFiles installed;
        std::set<fs::path> installed_files;
        std::optional<fs::path> header_destination;
        for (const auto &installer : directory.at("installers")) {
            const auto type = installer.value("type", "");
            const auto destination = relative_install(*prefix, installer.value("destination", ""));
            if (type == "target") {
                auto owner_it = owners.find(installer.at("targetId").get<std::string>());
                if (owner_it == owners.end()) return {};
                auto &owner = owner_it->second;
                const auto &artifacts = owner.target.at("artifacts");
                const auto &destinations = owner.target.at("install").at("destinations");
                if (owner.installed || !direct_install(directory, installer) || installer.at("targetIndex") != owner.index ||
                    artifacts.size() != 1 || destinations.size() != 1 ||
                    fs::path(artifacts.at(0).at("path").get<std::string>()).extension() != ".a" ||
                    installer.at("paths") != Json::array({artifacts.at(0).at("path")}) ||
                    installer.at("destination") != destinations.at(0).at("path")) return {};
                owner.installed = true;
            }
            if (!destination || destination->empty() || *destination->begin() != "include") continue;
            if (type != "file" || !direct_install(directory, installer) || installer.contains("rename") ||
                installer.value("isOptional", false) || installer.value("isExcludeFromAll", false) ||
                (header_destination && *header_destination != *destination)) return {};
            header_destination = *destination;
            std::optional<std::string> group_owner;
            for (const auto &path : installer.at("paths")) {
                const auto file = root / path.get<std::string>();
                const auto owner = header_owners.find(file);
                if (owner == header_owners.end() || !installed_files.insert(file).second ||
                    (group_owner && *group_owner != owner->second)) return {};
                group_owner = owner->second;
                installed[owner->second].emplace(file.filename(), file);
            }
            if (!group_owner) return {};
        }
        for (const auto &[id, owner] : owners)
            if (!owner.installed || installed[id].size() != owner.headers.size()) return {};
        TargetHeaderFiles result;
        std::set<std::string> active;
        std::function<bool(const std::string &)> visit = [&](const std::string &id) {
            if (active.count(id)) return false;
            if (result.count(id)) return true;
            const auto owner = owners.find(id);
            if (owner == owners.end()) return false;
            active.insert(id);
            for (const auto &dep : owner->second.dependencies)
                if (!visit(dep)) return false;
            active.erase(id);
            result.emplace(id, installed.at(id));
            return true;
        };
        // Reject cycles even in unselected co-owners before attribution.
        for (const auto &[id, owner] : owners) if (!visit(id)) return {};
        result.clear();
        for (const auto &id : roots) if (!visit(id)) return {};
        return result;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
