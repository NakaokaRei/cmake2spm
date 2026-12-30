#pragma once

#include "installed_headers.hpp"
#include <set>

namespace cmake2spm {

// A sole root C target may search its configured directory for a private
// header that is not a target source. Require exact configure trace outputs,
// installed public headers, and fully accounted-for build input files.
std::optional<InstalledHeaderPlan> infer_traced_root_install_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const Json &headers, const fs::path &reply, const fs::path &root,
    const fs::path &build_root, const std::set<fs::path> &install_metadata);

// Recognize narrowly scoped non-compilation outputs in root configure trace:
// byte-identical COPYONLY outputs explicitly installed as documentation,
// a build-tree export of the selected target beside installed CMake metadata,
// and standard CPack output names when CPack was explicitly included.
std::set<fs::path> infer_installed_auxiliary_metadata(
    const fs::path &root, const fs::path &build, const std::string &target_name,
    const std::set<fs::path> &document_candidates, const std::set<fs::path> &install_metadata);

// A root static C target with no interface includes may still have an
// exact installed API and configure-generated private header inputs.
std::optional<InstalledHeaderPlan> infer_private_root_install_headers(
    const Json &configuration, const Json &entry, const Json &target,
    const Json &headers, const fs::path &root, const fs::path &build,
    const std::set<fs::path> &install_metadata, const fs::path &reply);

} // namespace cmake2spm
