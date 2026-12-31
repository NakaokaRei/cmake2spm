#include "installed_threads_probe.hpp"
#include "files.hpp"
#include "native_linux_libraries.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <iterator>

namespace cmake2spm {
namespace {

std::optional<fs::path> cmake_root(const fs::path &build) {
    const auto cache = build / "CMakeCache.txt";
    if (!fs::is_regular_file(cache) || cache != fs::canonical(cache) || fs::file_size(cache) > 2 * 1024 * 1024)
        return {};
    std::ifstream stream(cache);
    std::string line;
    static const std::string prefix = "CMAKE_ROOT:INTERNAL=";
    std::optional<fs::path> result;
    while (std::getline(stream, line)) {
        if (line.rfind(prefix, 0) != 0) continue;
        const fs::path path(line.substr(prefix.size()));
        if (result || !path.is_absolute() || path != fs::canonical(path) || !fs::is_directory(path)) return {};
        result = path;
    }
    if (!stream.eof()) return {};
    return result;
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool builtin_threads_creation(const Json &imported, const fs::path &root, const fs::path &builtin) {
    if (!fs::is_regular_file(builtin) || builtin != fs::canonical(builtin)) return false;
    const auto &trace = imported.at("backtraceGraph");
    const auto &nodes = trace.at("nodes");
    const auto &commands = trace.at("commands");
    const auto &files = trace.at("files");
    const auto &creation = nodes.at(imported.at("backtrace").get<std::size_t>());
    if (lower(commands.at(creation.at("command").get<std::size_t>()).get<std::string>()) != "add_library" ||
        files.at(creation.at("file").get<std::size_t>()) != builtin.generic_string() || !creation.contains("line")) return false;
    const auto &module = nodes.at(creation.at("parent").get<std::size_t>());
    if (module.contains("command") || files.at(module.at("file").get<std::size_t>()) != builtin.generic_string()) return false;
    const auto &call = nodes.at(module.at("parent").get<std::size_t>());
    if (lower(commands.at(call.at("command").get<std::size_t>()).get<std::string>()) != "find_package" ||
        files.at(call.at("file").get<std::size_t>()) != "CMakeLists.txt" || !call.contains("line")) return false;
    const auto &top = nodes.at(call.at("parent").get<std::size_t>());
    return !top.contains("parent") && !top.contains("command") &&
           files.at(top.at("file").get<std::size_t>()) == "CMakeLists.txt" &&
           fs::is_regular_file(root / "CMakeLists.txt");
}

} // namespace

bool verify_unused_threads_probe(const Json &configuration, const Json &owner,
    const fs::path &reply, const fs::path &root, const fs::path &build) {
    try {
        if (configuration.at("targets").size() != 1 || configuration.at("targets").at(0).at("id") != owner.at("id"))
            return false;
        for (const auto *key : {"link", "archive", "linkLibraries", "interfaceLinkLibraries", "dependencies",
                               "orderDependencies", "compileDependencies", "interfaceCompileDependencies",
                               "fileDependencies", "objectDependencies"})
            if (populated(owner, key)) return false;
        const auto &abstract = configuration.at("abstractTargets");
        if (abstract.size() != 1) return false;
        const auto &entry = abstract.at(0);
        if (entry.at("name") != "Threads::Threads" || entry.at("projectIndex") != configuration.at("targets").at(0).at("projectIndex"))
            return false;
        const auto &dir = configuration.at("directories").at(entry.at("directoryIndex").get<std::size_t>());
        if (dir.at("source") != "." || dir.at("build") != "." || dir.at("abstractTargetIndexes") != Json::array({0}))
            return false;
        const auto imported = read_reply(reply_file(reply, entry));
        if (imported.at("id") != entry.at("id") || imported.at("name") != entry.at("name") ||
            imported.at("type") != "INTERFACE_LIBRARY" || !imported.value("abstract", false) ||
            !imported.value("imported", false) || !imported.value("local", false) ||
            imported.at("paths") != Json{{"source","."},{"build","."}} || !imported.at("sources").empty()) return false;
        // No other evaluated usage requirement can be silently discarded,
        // including keys introduced in later File API versions.
        static const std::set<std::string> identity{
            "id","name","type","abstract","imported","local","paths","sources","backtrace","backtraceGraph","codemodelVersion"};
        for (const auto &item : imported.items())
            if (!identity.count(item.key())) return false;
        const auto modules = cmake_root(build);
        return modules && builtin_threads_creation(imported, root, *modules / "Modules/FindThreads.cmake");
    } catch (const std::exception &) {
        return false;
    }
}

bool verify_native_libc_threads_link(const Json &configuration, const Json &owner,
    const Json &entry, const Json &imported, const Json &link,
    const fs::path &root, const fs::path &build) {
    try {
        const auto &targets = configuration.at("targets");
        if (!targets.is_array() || owner.at("type") != "STATIC_LIBRARY" || owner.value("imported",false) ||
            owner.at("compileGroups").size() != 1) return false;
        const auto same_owner = [&](const Json &candidate) { return candidate.at("id") == owner.at("id"); };
        if (std::count_if(targets.begin(),targets.end(),same_owner) != 1) return false;
        const auto owner_entry = std::find_if(targets.begin(),targets.end(),same_owner);
        if (owner_entry->at("name") != owner.at("name")) return false;
        const auto owner_ordinal = std::distance(targets.begin(),owner_entry);
        for (const auto *key : {"link", "orderDependencies", "fileDependencies",
                                "objectDependencies", "linkDirectories", "interfaceLinkDirectories",
                                "linkOptions", "interfaceLinkOptions"})
            if (populated(owner,key)) return false;
        if (entry.at("name") != "Threads::Threads" ||
            entry.at("projectIndex") != owner_entry->at("projectIndex") ||
            imported.at("id") != entry.at("id") || imported.at("name") != entry.at("name") ||
            imported.at("type") != "INTERFACE_LIBRARY" || !imported.value("abstract",false) ||
            !imported.value("imported",false) || !imported.value("local",false) ||
            imported.at("paths") != Json{{"source","."},{"build","."}} ||
            imported.value("sources",Json::array()) != Json::array()) return false;
        const auto &directories = configuration.at("directories");
        const auto imported_directory = entry.at("directoryIndex").get<std::size_t>();
        const auto owner_directory = owner_entry->at("directoryIndex").get<std::size_t>();
        const auto &dir = directories.at(imported_directory);
        if (dir.at("source") != "." || dir.at("build") != "." || dir.contains("parentIndex")) return false;
        const auto &owner_dir = directories.at(owner_directory);
        const fs::path owner_source(owner.at("paths").at("source").get<std::string>());
        const fs::path owner_build(owner.at("paths").at("build").get<std::string>());
        if (owner_dir.at("source") != owner_source.generic_string() ||
            owner_dir.at("build") != owner_build.generic_string() ||
            owner_dir.at("projectIndex") != dir.at("projectIndex") ||
            std::count(owner_dir.at("targetIndexes").begin(),owner_dir.at("targetIndexes").end(),Json(owner_ordinal)) != 1)
            return false;
        // The root imported target is visible in one immediate project-owned
        // child directory. Prove the directory edge and exact source/build
        // roots, rather than treating an arbitrary scoped import as global.
        if (owner_directory != imported_directory) {
            if (directories.size() != 2 || owner_dir.at("parentIndex") != imported_directory ||
                dir.at("childIndexes") != Json::array({owner_directory}) || owner_source != owner_build ||
                owner_source == "." || owner_source == ".." ||
                !std::regex_match(owner_source.generic_string(),std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")) ||
                !fs::is_directory(root / owner_source) || root / owner_source != fs::canonical(root / owner_source) ||
                !fs::is_directory(build / owner_build) || build / owner_build != fs::canonical(build / owner_build))
                return false;
        } else if (owner_source != "." || owner_build != ".") return false;
        const auto owner_script = owner_source == "." ? std::string("CMakeLists.txt")
                                                       : (owner_source / "CMakeLists.txt").generic_string();
        if (!fs::is_regular_file(root / owner_script) || root / owner_script != fs::canonical(root / owner_script))
            return false;
        const auto &abstract = configuration.at("abstractTargets");
        if (std::count(abstract.begin(),abstract.end(),entry) != 1 ||
            std::count_if(abstract.begin(),abstract.end(),[&](const Json &other) {
                return other.at("id") == entry.at("id") || other.at("name") == entry.at("name");
            }) != 1) return false;
        const auto ordinal = std::distance(abstract.begin(),std::find(abstract.begin(),abstract.end(),entry));
        if (std::count(dir.at("abstractTargetIndexes").begin(),dir.at("abstractTargetIndexes").end(),Json(ordinal)) != 1)
            return false;
        static const std::set<std::string> identity{
            "id","name","type","abstract","imported","local","paths","sources","backtrace","backtraceGraph","codemodelVersion"};
        for (const auto &item : imported.items())
            if (!identity.count(item.key())) return false;
        if (link.size() != 2 || link.at("id") != imported.at("id") || !is_direct_link(owner,link)) return false;
        // Prove the direct Threads edge and every additional direct source
        // edge independently. Source dependencies remain in the actual graph;
        // no inherited requirement at the Threads link site may be discarded.
        const auto &direct_links = owner.at("linkLibraries");
        if (owner.at("interfaceLinkLibraries") != direct_links ||
            std::count(direct_links.begin(),direct_links.end(),link) != 1) return false;
        const auto &graph = owner.at("backtraceGraph");
        const auto root_link_site = [&](const Json &edge) {
            if (!is_direct_link(owner,edge)) return false;
            const auto &site = graph.at("nodes").at(edge.at("backtrace").get<std::size_t>());
            if (!site.contains("line") || graph.at("files").at(site.at("file").get<std::size_t>()) != owner_script)
                return false;
            const auto &parent = graph.at("nodes").at(site.at("parent").get<std::size_t>());
            return !parent.contains("command") && !parent.contains("parent") &&
                   graph.at("files").at(parent.at("file").get<std::size_t>()) == owner_script;
        };
        if (!root_link_site(link)) return false;
        Json expected_compile = Json::array({link}), source_links = Json::array();
        std::set<std::string> source_ids;
        std::set<std::size_t> source_sites;
        const auto native_library = [](const Json &edge) -> std::string {
            const auto fragment = edge.value("fragment","");
            if (fragment == "m" || fragment == "-lm") return "m";
            if (fragment == "rt" || fragment == "-lrt") return "rt";
            if (fragment == "pthread" || fragment == "-lpthread") return "pthread";
            return {};
        };
        std::set<std::string> native_libraries;
        const auto reply = build / ".cmake/api/v1/reply";
        for (const auto &other : direct_links) {
            if (other == link) continue;
            if (other.contains("fragment")) {
                const auto name = native_library(other);
                if (name.empty() || !native_libraries.insert(name).second ||
                    !verified_linux_system_link(owner,other,build)) return false;
                continue;
            }
            if (other.size() != 2 || !other.contains("id") || !root_link_site(other) ||
                other.at("backtrace") == link.at("backtrace")) return false;
            const auto child_id = other.at("id").get<std::string>();
            if (child_id == owner.at("id") || !source_ids.insert(child_id).second) return false;
            const auto child_match = [&](const Json &candidate) { return candidate.at("id") == child_id; };
            if (std::count_if(targets.begin(),targets.end(),child_match) != 1) return false;
            const auto child = std::find_if(targets.begin(),targets.end(),child_match);
            if (child->at("projectIndex") != owner_entry->at("projectIndex")) return false;
            const auto info = read_reply(reply_file(reply,*child));
            if (info.at("id") != child_id || info.at("name") != child->at("name") ||
                info.at("type") != "STATIC_LIBRARY" || info.value("imported",false) ||
                populated(info,"objectDependencies") || populated(info,"archive")) return false;
            const auto &paths = info.at("paths");
            const auto source = fs::weakly_canonical(root / paths.at("source").get<std::string>());
            const auto binary = fs::weakly_canonical(build / paths.at("build").get<std::string>());
            if (!within(root,source) || !within(build,binary) || within(build / "_deps",binary)) return false;
            source_sites.insert(other.at("backtrace").get<std::size_t>());
            source_links.push_back(other);
            expected_compile.push_back(other);
        }
        const auto same_edges = [](const Json &actual, const Json &expected) {
            return actual.is_array() && actual.size() == expected.size() &&
                std::all_of(expected.begin(),expected.end(),[&](const Json &edge) {
                    return std::count(actual.begin(),actual.end(),edge) == 1;
                });
        };
        if (!same_edges(owner.at("compileDependencies"),expected_compile)) return false;
        // CMake also reports transitive build dependencies at the original
        // direct source-link site. Compute the source closure from the same
        // evaluated targets; a transitive dependency is never itself treated
        // as a direct native Threads link.
        std::map<std::string,std::set<std::string>> closures;
        std::set<std::string> active;
        std::function<bool(const std::string &)> visit = [&](const std::string &id) {
            if (id == owner.at("id") || active.count(id)) return false;
            if (closures.count(id)) return true;
            const auto member = [&](const Json &candidate) { return candidate.at("id") == id; };
            if (std::count_if(targets.begin(),targets.end(),member) != 1) return false;
            const auto candidate = std::find_if(targets.begin(),targets.end(),member);
            if (candidate->at("projectIndex") != owner_entry->at("projectIndex")) return false;
            const auto info = read_reply(reply_file(reply,*candidate));
            if (info.at("id") != id || info.at("name") != candidate->at("name") ||
                info.at("type") != "STATIC_LIBRARY" || info.value("imported",false) ||
                populated(info,"objectDependencies") || populated(info,"archive")) return false;
            const auto &paths = info.at("paths");
            const auto source = fs::weakly_canonical(root / paths.at("source").get<std::string>());
            const auto binary = fs::weakly_canonical(build / paths.at("build").get<std::string>());
            if (!within(root,source) || !within(build,binary) || within(build / "_deps",binary)) return false;
            active.insert(id);
            std::set<std::string> members{id};
            for (const auto &edge : info.value("linkLibraries",Json::array())) {
                if (!is_direct_link(info,edge)) return false;
                if (edge.contains("fragment")) {
                    if (edge.contains("id") || native_library(edge) != "m") return false;
                    continue;
                }
                const auto child = edge.at("id").get<std::string>();
                if (child == imported.at("id")) continue; // independently verified in graph conversion
                if (!visit(child)) return false;
                members.insert(closures.at(child).begin(),closures.at(child).end());
            }
            active.erase(id);
            closures.emplace(id,std::move(members));
            return true;
        };
        std::map<std::string,std::set<std::size_t>> reachable_sites;
        for (const auto &edge : source_links) {
            const auto id = edge.at("id").get<std::string>();
            if (!visit(id)) return false;
            for (const auto &member : closures.at(id))
                reachable_sites[member].insert(edge.at("backtrace").get<std::size_t>());
        }
        std::set<std::string> seen_dependencies;
        for (const auto &edge : owner.value("dependencies",Json::array())) {
            const auto id = edge.value("id","");
            const auto site = reachable_sites.find(id);
            if (edge.size() != 2 || !edge.contains("backtrace") || site == reachable_sites.end() ||
                !site->second.count(edge.at("backtrace").get<std::size_t>()) || !seen_dependencies.insert(id).second) return false;
        }
        if (seen_dependencies.size() != reachable_sites.size()) return false;
        const auto public_compile = owner.value("interfaceCompileDependencies",Json::array());
        if (!public_compile.is_array() ||
            std::any_of(public_compile.begin(),public_compile.end(),[&](const Json &edge) {
                return std::count(expected_compile.begin(),expected_compile.end(),edge) != 1 ||
                       std::count(public_compile.begin(),public_compile.end(),edge) != 1;
            })) return false;
        // CMake File API can omit interface definitions on the abstract
        // imported target itself while reporting them in the owner's compile
        // group at the link backtrace. Prove the owner's usage independently.
        const auto &group = owner.at("compileGroups").at(0);
        const auto direct_setting = [&](const Json &setting, const std::string &command) {
            if (!setting.contains("backtrace") || setting.at("backtrace") == link.at("backtrace") ||
                setting.contains("fromDependency")) return false;
            if (source_sites.count(setting.at("backtrace").get<std::size_t>())) return true;
            const auto &site = graph.at("nodes").at(setting.at("backtrace").get<std::size_t>());
            return site.contains("command") &&
                   graph.at("commands").at(site.at("command").get<std::size_t>()) == command &&
                   graph.at("files").at(site.at("file").get<std::size_t>()) == owner_script;
        };
        for (const auto &setting : group.value("defines",Json::array()))
            if (!direct_setting(setting,"target_compile_definitions")) return false;
        for (const auto &setting : group.value("includes",Json::array()))
            if (!direct_setting(setting,"target_include_directories")) return false;
        for (const auto &fragment : group.value("compileCommandFragments",Json::array())) {
            if (direct_setting(fragment,"target_compile_options")) continue;
            // File API emits global driver flags as one unowned fragment.
            // Restrict to known diagnostics, standard and PIC flags; the
            // normal compiler-settings phase still validates every token and
            // applies only explicitly selected omissions.
            if (fragment.size() != 1) return false;
            auto flags = split_flags(fragment.value("fragment",""));
            flags.erase(std::remove_if(flags.begin(),flags.end(),[](const auto &flag) {
                return std::regex_match(flag,std::regex(R"(-std=(c|gnu|c\+\+|gnu\+\+)[A-Za-z0-9]+)"));
            }),flags.end());
            if (!unmapped_compile_flags(flags,{"-fPIC"},true).empty()) return false;
        }
        for (const auto *key : {"precompileHeaders","sysroot","frameworks"})
            if (populated(group,key)) return false;
        const auto modules = cmake_root(build);
        if (!modules) return false;
        const auto builtin = *modules / "Modules/FindThreads.cmake";
        return builtin_threads_creation(imported, root, builtin) &&
               verified_linux_libc_threads_probe(build, builtin, owner.at("compileGroups").at(0).at("language").get<std::string>());
    } catch (const std::exception &) {
        return false;
    }
}

Json native_threads_source_layout_view(const Json &configuration, const Json &owner,
    const fs::path &reply, const fs::path &root, const fs::path &build) {
    try {
        for (const auto &entry : configuration.value("abstractTargets",Json::array())) {
            if (entry.value("name","") != "Threads::Threads") continue;
            const auto imported = read_reply(reply_file(reply,entry));
            for (const auto &link : owner.value("linkLibraries",Json::array())) {
                if (link.value("id","") != entry.at("id") ||
                    !verify_native_libc_threads_link(configuration,owner,entry,imported,link,root,build))
                    continue;
                Json projected = owner;
                for (const auto *key : {"linkLibraries","interfaceLinkLibraries","compileDependencies","interfaceCompileDependencies"}) {
                    if (!projected.contains(key)) continue;
                    auto &edges = projected.at(key);
                    const auto match = std::find(edges.begin(),edges.end(),link);
                    if (match != edges.end()) edges.erase(match);
                }
                return projected;
            }
        }
    } catch (const std::exception &) {
        // A missing or unproven import never changes the source graph view.
    }
    return owner;
}

} // namespace cmake2spm
