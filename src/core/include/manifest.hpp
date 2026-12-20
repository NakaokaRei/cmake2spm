#pragma once

#include "package_map.hpp"

#include <map>
#include <set>
#include <vector>

namespace cmake2spm {

struct Target {
    std::string name;
    bool cxx = false;
    bool dynamic = false;
    bool executable = false;
    fs::path headers;
    fs::path directory = ".";
    std::vector<fs::path> source_inputs;
    std::map<std::string, fs::path> include_settings;
    Strings sources, settings, libraries, dependencies;
    std::set<std::string> reachable;
    std::set<fs::path> object_artifacts;
    std::vector<fs::path> executable_archive_chain;
};

std::string swift(const std::string &value);
std::string render_manifest(const fs::path &root, const std::string &module_name,
                            const std::map<std::string, Target> &converted, const Target &primary,
                            const std::string &c_dialect, const std::string &cxx_standard,
                            const PackageMappings &mappings, const Strings &resources,
                            const std::string &macos_minimum, bool has_configured_resources = false,
                            const Strings &product_ids = {}, const Strings &target_excludes = {},
                            const std::string &ios_minimum = {});

} // namespace cmake2spm
