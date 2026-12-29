#pragma once

#include "conversion.hpp"

#include <set>
#include <vector>

namespace cmake2spm {

// Compare package-relative paths case-insensitively on every host so the
// generated package has the same collision checks on macOS and Linux.
fs::path portable_target_path(const fs::path &path);

// Keeps explicit target exclusions and the inputs protected by their use.
// Staging additionally records inputs to suppress unsafe localization advice.
class TargetExclusions {
public:
    TargetExclusions(const fs::path &root, const Strings &requested, bool staged_output);
    void protect(const fs::path &path, const char *kind);
    bool overlaps(const fs::path &relative_path) const;
    const Strings &entries() const { return target_excludes; }

private:
    fs::path root;
    bool staged_output;
    Strings target_excludes;
    std::vector<fs::path> folded_target_excludes;
    std::set<fs::path> exclusion_protected_paths;
};

} // namespace cmake2spm
