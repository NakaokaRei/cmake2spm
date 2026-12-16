#pragma once

#include "files.hpp"

namespace cmake2spm {

inline constexpr const char *resource_target_directory = "SwiftPMResources";

class ResourcePlan {
public:
    ResourcePlan(const fs::path &root, const Strings &paths);
    void write_target(const fs::path &root) const;

private:
    TempDirectory snapshot;
};

} // namespace cmake2spm
