#include "installed_threads_probe.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>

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
        if (!modules) return false;
        const auto builtin = *modules / "Modules/FindThreads.cmake";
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
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace cmake2spm
