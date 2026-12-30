#pragma once

#include "manifest.hpp"

namespace cmake2spm {

// Validate composition of explicitly selected resources with other package
// inputs. No source or staging mutation: ResourcePlan owns the data snapshot.
class ResourceCompatibility {
public:
    ResourceCompatibility(bool enabled, const fs::path &root, const Strings &requested,
                          const PackageMappings &mappings);
    void reject_bundle(const fs::path &bundle) const;
    void reject_archive(const fs::path &archive) const;
    void reject_fetched_tree(const fs::path &source) const;
    void validate_targets(const std::string &module_name,
                          const std::map<std::string, BinaryMapping> &binaries,
                          const std::map<std::string, Target> &converted,
                          const std::set<std::string> &converted_sources) const;
private:
    bool enabled_;
    fs::path root_;
    Strings requested_;
    std::set<std::string> local_paths_;
    void reject_tree(const fs::path &relative, const char *message) const;
};

} // namespace cmake2spm
