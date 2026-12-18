#pragma once

#include "files.hpp"

namespace cmake2spm {

inline constexpr const char *resource_target_directory = "SwiftPMResources";

Strings expand_resource_directories(const fs::path &project, const Strings &directories);

class ResourcePlan {
public:
    ResourcePlan(const fs::path &root, const Strings &paths, const Strings &extensions);
    void add_configured(const fs::path &build_root, const Strings &paths);
    void write_target(const fs::path &root) const;

private:
    std::set<std::string> extra_extensions;
    void add(const fs::path &directory, const Strings &paths, bool configured);
    TempDirectory snapshot;
    std::map<std::string, fs::path> folded_paths;
    std::set<fs::path> requested_files;
};

} // namespace cmake2spm
