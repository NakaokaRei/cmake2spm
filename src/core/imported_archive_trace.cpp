#include "inferred_archive.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <stdexcept>

namespace cmake2spm {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Strings = std::vector<std::string>;

void require(bool condition) {
    if (!condition)
        throw std::runtime_error("UNKNOWN IMPORTED archive requires an evaluated local archive and unchanged usage requirements");
}

Strings list(const std::string &value) {
    Strings result;
    for (std::size_t start = 0;;) {
        const auto end = value.find(';', start);
        result.push_back(value.substr(start, end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return result;
}
bool contains_target(const std::string &value, const std::string &name) {
    const auto names = list(value);
    return std::find(names.begin(), names.end(), name) != names.end();
}
bool config_name(const std::string &value) {
    return std::regex_match(value, std::regex("[A-Za-z0-9_+-][A-Za-z0-9_.+-]*"));
}

struct ImportProperties {
    bool created = false;
    std::map<std::string, fs::path> locations;
    std::set<std::string> configurations;
    void write(const std::string &property, const std::string &value, bool append) {
        constexpr const char *location_prefix = "IMPORTED_LOCATION_";
        if (property == "IMPORTED_LOCATION" || property.rfind(location_prefix, 0) == 0) {
            require(!append);
            auto config = property == "IMPORTED_LOCATION" ? std::string{} :
                property.substr(std::char_traits<char>::length(location_prefix));
            require(config.empty() ? property == "IMPORTED_LOCATION" : config_name(config));
            const fs::path archive(value);
            require(archive.is_absolute() && archive.extension() == ".a" &&
                    fs::is_regular_file(archive) && archive == fs::canonical(archive));
            if (locations.count(config)) require(locations.at(config) == archive);
            // Even a location for a different configuration must agree.
            if (!locations.empty()) require(locations.begin()->second == archive);
            locations[config] = archive;
        } else if (property == "IMPORTED_CONFIGURATIONS") {
            for (auto config : list(value)) {
                require(config_name(config));
                std::transform(config.begin(), config.end(), config.begin(),
                    [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                configurations.insert(config);
            }
        } else {
            // The File API independently verifies the ordinary include
            // directory, header set, SYSTEM bit, and consumer edges. Anything
            // else could alter selection or usage, even in another config.
            require(property == "INTERFACE_INCLUDE_DIRECTORIES" || property == "SYSTEM" ||
                    property == "IMPORTED_GLOBAL");
        }
    }
    fs::path archive() const {
        require(created && !locations.empty());
        if (!locations.count("")) {
            require(!configurations.empty());
            for (const auto &config : configurations) require(locations.count(config));
        }
        return locations.begin()->second;
    }
};

void require_no_implicit_config_mappings(const fs::path &cache) {
    require(cache == fs::weakly_canonical(cache) && fs::is_regular_file(cache) &&
            fs::file_size(cache) <= 16 * 1024 * 1024);
    std::ifstream input(cache);
    std::string line;
    while (std::getline(input, line))
        require(line.rfind("CMAKE_MAP_IMPORTED_CONFIG_", 0) != 0);
    require(!input.bad());
}

fs::path trace_archive(const fs::path &trace, const std::string &name) {
    require(trace == fs::weakly_canonical(trace) && fs::is_regular_file(trace) &&
            fs::file_size(trace) <= 128 * 1024 * 1024);
    std::ifstream input(trace);
    std::string line;
    require(static_cast<bool>(std::getline(input, line)));
    const auto version = Json::parse(line, nullptr, false);
    require(version.is_object() && version.contains("version") &&
            version["version"].value("major", 0) == 1);
    ImportProperties properties;
    while (std::getline(input, line)) {
        const auto event = Json::parse(line, nullptr, false);
        require(event.is_object());
        const auto command = event.value("cmd", "");
        const auto args = event.value("args", Strings{});
        if (args.empty()) continue;
        // CMake can initialize MAP_IMPORTED_CONFIG_* from a variable at
        // target creation, not just a direct property assignment.
        if ((command == "set" || command == "unset" || command == "option") &&
                args.front().rfind("CMAKE_MAP_IMPORTED_CONFIG_", 0) == 0)
            require(false);
        if (command == "add_library" && args.front() == name) {
            require(!properties.created &&
                (args == Strings{name, "UNKNOWN", "IMPORTED"} ||
                 args == Strings{name, "UNKNOWN", "IMPORTED", "GLOBAL"}));
            properties.created = true;
        } else if (command == "set_target_properties") {
            const auto marker = std::find(args.begin(), args.end(), "PROPERTIES");
            if (std::none_of(args.begin(), marker, [&](const auto &arg) { return contains_target(arg, name); }))
                continue;
            require(properties.created && marker != args.end() && (args.end() - marker - 1) % 2 == 0);
            for (auto it = marker + 1; it != args.end(); it += 2)
                properties.write(*it, *(it + 1), false);
        } else if (command == "set_property" && args.front() == "TARGET") {
            const auto marker = std::find(args.begin(), args.end(), "PROPERTY");
            if (std::none_of(args.begin() + 1, marker, [&](const auto &arg) { return contains_target(arg, name); }))
                continue;
            require(properties.created && marker != args.end() && marker + 1 != args.end());
            require(std::find(args.begin() + 1, marker, "APPEND_STRING") == marker);
            const bool append = std::find(args.begin() + 1, marker, "APPEND") != marker;
            std::string value;
            for (auto it = marker + 2; it != args.end(); ++it) {
                if (it != marker + 2) value += ';';
                value += *it;
            }
            properties.write(*(marker + 1), value, append);
        } else if (command.rfind("target_", 0) == 0 && args.front() == name) {
            require(properties.created &&
                    (command == "target_include_directories" || command == "target_sources"));
        }
    }
    require(!input.bad());
    return properties.archive();
}
} // namespace

Json resolve_unknown_archive(const Json &target, const fs::path &build, const std::string &configuration) {
    const auto name = target.at("name").get<std::string>();
    require(target.value("imported", false) && target.value("abstract", false) &&
            target.value("type", "") == "UNKNOWN_LIBRARY" &&
            target.at("paths").value("source", "") == "." &&
            target.at("paths").value("build", "") == "." &&
            name.size() <= 100 &&
            std::regex_match(name, std::regex("[A-Za-z0-9_][A-Za-z0-9_.:+-]*")) &&
            (configuration.empty() || config_name(configuration)));
    require_no_implicit_config_mappings(build / "CMakeCache.txt");
    const auto archive = trace_archive(build / "cmake2spm-unknown-archives.jsonl", name);
    auto resolved = target;
    resolved["type"] = "STATIC_LIBRARY";
    resolved["artifacts"] = Json::array({Json{{"path", archive.string()}}});
    return resolved;
}

} // namespace cmake2spm
